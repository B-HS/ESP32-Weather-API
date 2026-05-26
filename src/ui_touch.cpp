#include "ui_touch.hpp"
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include <Preferences.h>

namespace {
  constexpr uint8_t PIN_T_CLK  = 25;
  constexpr uint8_t PIN_T_CS   = 33;
  constexpr uint8_t PIN_T_MOSI = 32;
  constexpr uint8_t PIN_T_MISO = 39;
  constexpr uint8_t PIN_T_IRQ  = 36;

  constexpr const char* NVS_NS      = "touch";
  constexpr const char* NVS_KEY_CAL = "cal";

  SPIClass             touchSPI(VSPI);
  XPT2046_Touchscreen  ts(PIN_T_CS, PIN_T_IRQ);

  // 4-corner linear calibration. rawX/rawY are XPT2046 12-bit readings in the
  // controller's native axis. swap=true means the raw X axis corresponds to
  // screen Y (and vice versa). Four endpoint samples pin both axes.
  struct Cal {
    uint8_t  version;     // = 1
    uint8_t  swapXY;
    int16_t  rawX_at_screenXmin;
    int16_t  rawX_at_screenXmax;
    int16_t  rawY_at_screenYmin;
    int16_t  rawY_at_screenYmax;
  };

  Cal  g_cal   = {};
  bool g_valid = false;

  bool loadCal() {
    Preferences p;
    if (!p.begin(NVS_NS, true)) return false;
    Cal c = {};
    size_t got = p.getBytes(NVS_KEY_CAL, &c, sizeof(c));
    p.end();
    if (got != sizeof(c) || c.version != 1) return false;
    g_cal = c;
    return true;
  }

  void saveCal(const Cal& c) {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putBytes(NVS_KEY_CAL, &c, sizeof(c));
    p.end();
  }

  // Average a handful of raw readings while finger is held on the crosshair.
  void sampleRaw(int16_t* outX, int16_t* outY) {
    while (!ts.touched()) delay(10);
    uint32_t sx = 0, sy = 0;
    const int N = 16;
    for (int i = 0; i < N; i++) {
      TS_Point p = ts.getPoint();
      sx += p.x;
      sy += p.y;
      delay(12);
    }
    *outX = (int16_t)(sx / N);
    *outY = (int16_t)(sy / N);
    while (ts.touched()) delay(10);         // wait for lift
    delay(250);
  }

  void drawTarget(int cx, int cy) {
    tft.fillScreen(TFT_BLACK);
    tft.drawLine(cx - 10, cy, cx + 10, cy, TFT_MAGENTA);
    tft.drawLine(cx, cy - 10, cx, cy + 10, TFT_MAGENTA);
    tft.drawCircle(cx, cy, 6, TFT_MAGENTA);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("Tap the crosshair", tft.width() / 2, tft.height() / 2, 2);
  }

  void initController() {
    static bool inited = false;
    if (inited) return;
    touchSPI.begin(PIN_T_CLK, PIN_T_MISO, PIN_T_MOSI, PIN_T_CS);
    ts.begin(touchSPI);
    ts.setRotation(0);           // we apply our own rotation via calibration
    inited = true;
  }
}

bool touchInit() {
  initController();
  g_valid = loadCal();
  return g_valid;
}

void touchCalibrateAndSave() {
  initController();

  const int W = tft.width();
  const int H = tft.height();
  const int M = 15;

  struct Corner { int sx, sy; };
  const Corner corners[4] = {
    { M,     M     },   // TL
    { W - M, M     },   // TR
    { W - M, H - M },   // BR
    { M,     H - M },   // BL
  };

  int16_t rx[4], ry[4];

  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("Touch calibration",       W / 2, H / 2 - 12, 2);
  tft.drawString("Tap each crosshair once", W / 2, H / 2 + 8,  2);
  delay(1200);

  for (int i = 0; i < 4; i++) {
    drawTarget(corners[i].sx, corners[i].sy);
    sampleRaw(&rx[i], &ry[i]);
    Serial.printf("corner %d screen=(%d,%d) raw=(%d,%d)\n",
                  i, corners[i].sx, corners[i].sy, rx[i], ry[i]);
  }

  // Decide swap: between TL and TR, screen X moved by (W-2M), screen Y stayed
  // constant. Whichever raw axis moved more along that edge is the "X" axis.
  const int dRawX_edgeTL_TR = abs(rx[1] - rx[0]);
  const int dRawY_edgeTL_TR = abs(ry[1] - ry[0]);
  const bool swap = dRawY_edgeTL_TR > dRawX_edgeTL_TR;

  // After swap, pick endpoints. Screen-X min = TL/BL, max = TR/BR (average the
  // two corners at each X to reduce noise). Same for screen-Y using TL/TR vs
  // BL/BR.
  auto pick = [&](bool useRawY, int ci) -> int16_t {
    return useRawY ? ry[ci] : rx[ci];
  };
  const int16_t rawX_min = (pick(swap, 0) + pick(swap, 3)) / 2;  // TL+BL
  const int16_t rawX_max = (pick(swap, 1) + pick(swap, 2)) / 2;  // TR+BR
  const int16_t rawY_min = (pick(!swap, 0) + pick(!swap, 1)) / 2; // TL+TR
  const int16_t rawY_max = (pick(!swap, 2) + pick(!swap, 3)) / 2; // BR+BL

  Cal c = { 1, (uint8_t)(swap ? 1 : 0), rawX_min, rawX_max, rawY_min, rawY_max };
  saveCal(c);
  g_cal   = c;
  g_valid = true;

  Serial.printf("touch cal saved: swap=%u xMin=%d xMax=%d yMin=%d yMax=%d\n",
                c.swapXY, c.rawX_at_screenXmin, c.rawX_at_screenXmax,
                c.rawY_at_screenYmin, c.rawY_at_screenYmax);

  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.drawString("Calibration saved", W / 2, H / 2, 2);
  delay(700);
  tft.fillScreen(TFT_BLACK);
}

void touchClearCalibration() {
  Preferences p;
  if (!p.begin(NVS_NS, false)) return;
  p.remove(NVS_KEY_CAL);
  p.end();
  g_valid = false;
}

void touchWaitRelease(uint32_t debounceMs, uint32_t maxWaitMs) {
  uint32_t start = millis();
  while (ts.touched()) {
    delay(10);
    if (millis() - start > maxWaitMs) break;
  }
  delay(debounceMs);
}

bool touchRead(uint16_t* x, uint16_t* y) {
  if (!g_valid) return false;
  if (!ts.touched()) return false;

  TS_Point p = ts.getPoint();
  const int16_t r = g_cal.swapXY ? p.y : p.x;
  const int16_t s = g_cal.swapXY ? p.x : p.y;

  const int32_t spanX = (int32_t)g_cal.rawX_at_screenXmax - g_cal.rawX_at_screenXmin;
  const int32_t spanY = (int32_t)g_cal.rawY_at_screenYmax - g_cal.rawY_at_screenYmin;
  if (spanX == 0 || spanY == 0) return false;

  const int W = tft.width();
  const int H = tft.height();
  const int M = 15;

  int32_t sx = M + ((int32_t)(r - g_cal.rawX_at_screenXmin) * (W - 2 * M)) / spanX;
  int32_t sy = M + ((int32_t)(s - g_cal.rawY_at_screenYmin) * (H - 2 * M)) / spanY;
  if (sx < 0) sx = 0; if (sx >= W) sx = W - 1;
  if (sy < 0) sy = 0; if (sy >= H) sy = H - 1;

  *x = (uint16_t)sx;
  *y = (uint16_t)sy;
  return true;
}
