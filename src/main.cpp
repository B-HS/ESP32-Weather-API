#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <U8g2_for_TFT_eSPI.h>
#include "ui_display.hpp"
#include "ui_icons.hpp"
#include "ui_touch.hpp"
#include "ui_keyboard.hpp"
#include "ui_wifi_setup.hpp"
#include "data_prefs.hpp"
#include "net_weather.hpp"
#include "ui_location_search.hpp"
#include "ui_settings.hpp"
#include "ui_display_settings.hpp"

TFT_eSPI tft = TFT_eSPI();
U8g2_for_TFT_eSPI u8f;

// ============================================================================
// CANVAS — landscape 320 × 240 on CYD ILI9341_2_DRIVER
// ============================================================================
static constexpr int CANVAS_W = 320;
static constexpr int CANVAS_H = 240;

// ============================================================================
// UI SWITCHES
// ============================================================================
static constexpr bool SHOW_CANVAS_BOUNDARY = true;
static constexpr bool SHOW_CURRENT_CARD    = true;
static constexpr bool SHOW_HOURLY_STRIP    = true;
static constexpr bool SHOW_STATUS_BAR      = true;

// Dev switch.
static constexpr bool FORCE_RECALIBRATE = false;

// App state machine — boot decision tree, sub-screen transitions, auto-refresh
enum class AppState : uint8_t {
  BOOT, WIFI_SETUP, LOCATION_SEARCH, WEATHER, SETTINGS, DISPLAY_SETTINGS
};
static AppState g_appState = AppState::BOOT;

// Display sleep schedule (configured via Settings → Display)
static DisplaySleep g_sleep            = { false, 22, 6 };
static uint32_t     g_wakeUntilMs      = 0;        // while millis() < this, stay awake
static bool         g_backlightIsOn    = true;
static constexpr uint32_t WAKE_DURATION_MS = 30 * 1000;

// Weather fetch cadence
static constexpr uint32_t WEATHER_REFRESH_MS         = 10 * 60 * 1000;   // 10 min
static constexpr uint32_t WIFI_RECONNECT_INTERVAL_MS = 15 * 60 * 1000;   // 15 min
static uint32_t g_lastFetchAt     = 0;
static uint32_t g_lastReconnectAt = 0;

// Edge-detection guard so a still-held finger from the previous screen doesn't
// immediately bounce us back into settings on entering WEATHER.
static bool g_weatherPrevDown = false;

// Heap monitoring — prints free/min/largest-block every minute so long-running
// drift (leaks, fragmentation) is visible in the serial log.
static constexpr uint32_t HEAP_LOG_INTERVAL_MS = 60 * 1000;
static uint32_t g_lastHeapLogAt = 0;

// Scheduled daily reboot at 00:00 and 12:00 KST as a safety net against any
// slow leaks we can't catch through the heap log. De-duped so we fire at most
// once per (mday, hour) tuple.
static int g_lastRebootKey = -1;

// Loaded from NVS at boot; falls back to Seoul.
static int    g_nx       = 60;
static int    g_ny       = 127;
static String g_locName  = "Seoul";

static WeatherNow    g_now = {};
static WeatherHourly g_hourly[WEATHER_HOURLY_MAX];
static int           g_hourlyN       = 0;
static int           g_hourlyStart   = 0;
static float         g_todayLow      = 0.0f;
static float         g_todayHigh     = 0.0f;
static char          g_timeStr[8]    = "--:--";
static char          g_lastUpdStr[48]= "Last update --/-- --:--:--";
static bool          g_wifiConnected = false;
static bool          g_fetchOk       = false;   // last fetch attempt succeeded

// ============================================================================
// FONTS
// ============================================================================
namespace Fonts {
  static constexpr auto ASCII_7  = u8g2_font_5x7_tr;
  static constexpr auto ASCII_8  = u8g2_font_5x8_tr;
  static constexpr auto ASCII_10 = u8g2_font_6x10_tr;
  static constexpr auto ASCII_11 = u8g2_font_6x12_tr;
  static constexpr auto ASCII_13 = u8g2_font_profont15_tr;
  static constexpr auto ASCII_15 = u8g2_font_profont17_tr;
  static constexpr auto ASCII_18 = u8g2_font_helvR14_tr;
  static constexpr auto ASCII_22 = u8g2_font_helvR18_tr;
  static constexpr auto ASCII_28 = u8g2_font_helvR24_tr;

  static constexpr auto DIGITS_16 = u8g2_font_logisoso16_tn;
  static constexpr auto DIGITS_18 = u8g2_font_logisoso18_tn;
  static constexpr auto DIGITS_22 = u8g2_font_logisoso22_tn;
  static constexpr auto DIGITS_26 = u8g2_font_logisoso26_tn;
  static constexpr auto DIGITS_28 = u8g2_font_logisoso28_tn;
  static constexpr auto DIGITS_32 = u8g2_font_logisoso32_tn;
  static constexpr auto DIGITS_38 = u8g2_font_logisoso38_tn;
  static constexpr auto DIGITS_46 = u8g2_font_logisoso46_tn;
  static constexpr auto DIGITS_50 = u8g2_font_logisoso50_tn;

  static constexpr auto WEATHER_16 = u8g2_font_open_iconic_weather_2x_t;
  static constexpr auto WEATHER_32 = u8g2_font_open_iconic_weather_4x_t;
  static constexpr auto WEATHER_48 = u8g2_font_open_iconic_weather_6x_t;
  static constexpr auto WEATHER_64 = u8g2_font_open_iconic_weather_8x_t;

  static constexpr auto EMBED_8  = u8g2_font_open_iconic_embedded_1x_t;
  static constexpr auto EMBED_16 = u8g2_font_open_iconic_embedded_2x_t;
}

// ============================================================================
// DEBUG BOUNDARY
// ============================================================================
namespace Boundary {
  static constexpr uint16_t BOX_COLOR = 0x2104;   // ~#202020 very dark grey
  static constexpr auto     LABEL_FONT = Fonts::ASCII_10;
}

// ============================================================================
// LAYOUT — 320 × 240 landscape
//    0..14    Status bar (top-left, wifi 8px + "Connected")
//   14..104   Current card (bigger: temp + time at 46 px, stats below)
//  104..108   Divider
//  108..232   Hourly strip (2 rows × 6 cells, icons 16 px)
// ============================================================================

namespace Card {
  // Top row centered horizontally. icon(32) + gap + temp(~94) + gap +
  // deg(~20) + gap + time(~118) = ~280. Center start ≈ (320-280)/2 = 20.
  static constexpr int  ICON_X    = 10;
  static constexpr int  ICON_Y    = 68;
  static constexpr auto ICON_FONT  = Fonts::WEATHER_32;
  static constexpr auto ICON_COLOR = TFT_YELLOW;

  static constexpr int  TEMP_X    = 44;
  static constexpr int  TEMP_Y    = 72;
  static constexpr auto TEMP_FONT  = Fonts::DIGITS_50;
  static constexpr auto TEMP_COLOR = TFT_WHITE;

  static constexpr int  DEG_X    = 130;
  static constexpr int  DEG_Y    = 44;
  static constexpr auto DEG_FONT = Fonts::DIGITS_22;

  static constexpr int  TIME_X    = 170;   // extra gap from the degree mark
  static constexpr int  TIME_Y    = 72;
  static constexpr auto TIME_FONT  = Fonts::DIGITS_50;
  static constexpr auto TIME_COLOR = TFT_CYAN;

  // Single info line below the temp/time block: Low/High + stats inline
  static constexpr int  INFO_Y        = 90;
  static constexpr auto INFO_FONT     = Fonts::ASCII_8;
  static constexpr auto MINMAX_COLOR  = TFT_LIGHTGREY;
  static constexpr auto LABEL_COLOR   = TFT_DARKGREY;
  static constexpr auto VALUE_COLOR   = TFT_WHITE;

  static constexpr int  ARROW_RADIUS = 6;
  static constexpr auto ARROW_COLOR  = TFT_WHITE;

  static constexpr int  DIVIDER_Y = 96;
}

namespace Hourly {
  // 7 cells × 2 rows = 14. 320 / 7 = ~45 per cell.
  static constexpr int  ROW1_Y   = 108;
  static constexpr int  ROW2_Y   = 170;
  static constexpr int  COL_W    = 45;
  static constexpr int  START_X  = 3;
  static constexpr int  COLS     = 7;

  // offsets inside each cell (~45 px wide)
  static constexpr int  HOUR_OFF_X = 2;
  static constexpr int  HOUR_OFF_Y = 9;
  static constexpr int  ICON_OFF_X = 14;       // center 16 px icon in 45 px cell
  static constexpr int  ICON_OFF_Y = 30;
  static constexpr int  TEMP_OFF_X = 2;
  static constexpr int  TEMP_OFF_Y = 46;
  static constexpr int  POP_OFF_X  = 2;
  static constexpr int  POP_OFF_Y  = 56;

  static constexpr auto TEXT_FONT  = Fonts::ASCII_8;
  static constexpr auto TEMP_FONT  = Fonts::ASCII_10;
  static constexpr auto ICON_FONT  = Fonts::WEATHER_16;
  static constexpr auto HOUR_COLOR = TFT_LIGHTGREY;
  static constexpr auto ICON_COLOR = TFT_WHITE;
  static constexpr auto TEMP_COLOR = TFT_WHITE;
  static constexpr auto POP_COLOR  = TFT_CYAN;
  static constexpr auto REH_COLOR  = TFT_LIGHTGREY;
}

namespace StatusBar {
  // Top-left: wifi icon + "Connected"
  static constexpr int  ICON_X     = 4;
  static constexpr int  ICON_Y     = 11;
  static constexpr int  TEXT_X     = 16;
  static constexpr int  TEXT_Y     = 10;
  static constexpr auto TEXT_FONT  = Fonts::ASCII_8;
  static constexpr auto ICON_FONT  = Fonts::EMBED_8;
  static constexpr auto ICON_COLOR = TFT_GREEN;
  static constexpr auto TEXT_COLOR = TFT_LIGHTGREY;

  // Top-right: "Last update MM/DD hh:mm:ss (Day)"
  static constexpr int  LASTUPD_Y     = 10;
  static constexpr auto LASTUPD_COLOR = TFT_DARKGREY;
}

// ============================================================================
// Helpers
// ============================================================================

static void hline(int x, int y, int w, uint16_t c) {
  tft.drawFastHLine(x, y, w, c);
}

// Simple 6-ray snowflake with a short cross-stroke on each arm.
static void drawSnowflake(int cx, int cy, int radius, uint16_t color) {
  for (int i = 0; i < 6; i++) {
    float a = i * 60.0f * PI / 180.0f;
    float sa = sinf(a), ca = cosf(a);
    int ex = cx + (int)(sa * radius);
    int ey = cy - (int)(ca * radius);
    tft.drawLine(cx, cy, ex, ey, color);
    // cross stroke near the tip
    int mx = cx + (int)(sa * radius * 0.65f);
    int my = cy - (int)(ca * radius * 0.65f);
    float pa = a + PI / 2;                 // perpendicular
    float csa = sinf(pa), cca = cosf(pa);
    int len = radius / 3;
    tft.drawLine(mx - (int)(csa * len), my + (int)(cca * len),
                 mx + (int)(csa * len), my - (int)(cca * len), color);
  }
}

static void drawWindArrow(int cx, int cy, int radius, int degFrom, uint16_t color) {
  float a = (degFrom + 180) * PI / 180.0f;
  float sa = sinf(a), ca = cosf(a);
  int tipX  = cx + (int)(sa * radius);
  int tipY  = cy - (int)(ca * radius);
  int baseX = cx - (int)(sa * radius);
  int baseY = cy + (int)(ca * radius);
  float half = radius * 0.45f;
  int px = (int)(ca * half);
  int py = (int)(sa * half);
  tft.fillTriangle(tipX, tipY, baseX + px, baseY + py, baseX - px, baseY - py, color);
}

static const char* compass16(int deg) {
  static const char* dirs[16] = {
    "N","NNE","NE","ENE","E","ESE","SE","SSE",
    "S","SSW","SW","WSW","W","WNW","NW","NNW"
  };
  int idx = (int)((deg + 11) / 22.5f) % 16;
  if (idx < 0) idx += 16;
  return dirs[idx];
}

static void drawHourlyCell(int x, int y, const char* labelStr, int hourForIcon,
                           int sky, int pty, int temp, int popPercent, int rehPercent) {
  auto g = glyphForSkyPty(sky, pty, hourForIcon);
  const int W = Hourly::COL_W;
  char buf[16];

  u8f.setBackgroundColor(TFT_BLACK);

  u8f.setFont(Hourly::TEXT_FONT);
  u8f.setForegroundColor(Hourly::HOUR_COLOR);
  {
    int w = u8f.getUTF8Width(labelStr);
    u8f.setCursor(x + (W - w) / 2, y + Hourly::HOUR_OFF_Y);
    u8f.print(labelStr);
  }

  // Icon: 16-px glyph centered
  int iconX = x + (W - 16) / 2;
  if (g.cp == GLYPH_SNOWFLAKE) {
    drawSnowflake(iconX + 8, y + Hourly::ICON_OFF_Y - 8, 8, Hourly::ICON_COLOR);
  } else {
    u8f.setFont(Hourly::ICON_FONT);
    u8f.setForegroundColor(Hourly::ICON_COLOR);
    u8f.setCursor(iconX, y + Hourly::ICON_OFF_Y);
    u8f.write(g.cp);
  }

  u8f.setFont(Hourly::TEMP_FONT);
  u8f.setForegroundColor(Hourly::TEMP_COLOR);
  snprintf(buf, sizeof(buf), "%d°", temp);
  {
    int w = u8f.getUTF8Width(buf);
    u8f.setCursor(x + (W - w) / 2, y + Hourly::TEMP_OFF_Y);
    u8f.print(buf);
  }

  // Combined pop/reh line "20% 70%" — no slash, color difference carries the
  // distinction (pop = cyan, reh = grey).
  char popBuf[8], rehBuf[8];
  snprintf(popBuf, sizeof(popBuf), "%d%%",  popPercent);
  snprintf(rehBuf, sizeof(rehBuf), " %d%%", rehPercent);
  u8f.setFont(Hourly::TEXT_FONT);
  int popW = u8f.getUTF8Width(popBuf);
  int rehW = u8f.getUTF8Width(rehBuf);
  int totalW = popW + rehW;
  int sx = x + (W - totalW) / 2;
  u8f.setForegroundColor(Hourly::POP_COLOR);
  u8f.setCursor(sx, y + Hourly::POP_OFF_Y);
  u8f.print(popBuf);
  u8f.setForegroundColor(Hourly::REH_COLOR);
  u8f.setCursor(sx + popW, y + Hourly::POP_OFF_Y);
  u8f.print(rehBuf);
}

// ============================================================================
// Weather helpers — fetch + format + render
// ============================================================================
static bool connectWifiFromNvs() {
  String ssid, pass;
  if (!loadWifiCred(ssid, pass)) return false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());
  for (int i = 0; i < 75 && WiFi.status() != WL_CONNECTED; i++) delay(200);
  return WiFi.status() == WL_CONNECTED;
}

static bool syncClock() {
  configTime(9 * 3600, 0, "time.google.com", "time.nist.gov", "pool.ntp.org");
  struct tm tm;
  for (int i = 0; i < 50; i++) {
    if (getLocalTime(&tm)) return true;
    delay(100);
  }
  return false;
}

static int selectHourlyStart(const WeatherHourly* arr, int n, const struct tm& t) {
  char key[13];
  snprintf(key, sizeof(key), "%04d%02d%02d%02d00",
           1900 + t.tm_year, 1 + t.tm_mon, t.tm_mday, t.tm_hour);
  for (int i = 0; i < n; i++) {
    String k = arr[i].fcstDate + arr[i].fcstTime;
    if (strcmp(k.c_str(), key) >= 0) return i;
  }
  return 0;
}

static void computeTodayLowHigh(const WeatherHourly* arr, int n,
                                const struct tm& t, float& low, float& high) {
  char dateKey[9];
  snprintf(dateKey, sizeof(dateKey), "%04d%02d%02d",
           1900 + t.tm_year, 1 + t.tm_mon, t.tm_mday);
  low = 99.0f; high = -99.0f;
  int matched = 0;
  for (int i = 0; i < n; i++) {
    if (arr[i].fcstDate == dateKey) {
      if (arr[i].temperature < low)  low  = arr[i].temperature;
      if (arr[i].temperature > high) high = arr[i].temperature;
      matched++;
    }
  }
  if (matched == 0) { low = 0; high = 0; }
}

static bool fetchWeather() {
  // All-or-nothing: stage into local buffers, only commit to g_now / g_hourly
  // if BOTH requests succeed. Prevents a half-refresh (e.g. current OK, hourly
  // failed) from wiping the previously-valid hourly strip.
  WeatherNow tmpNow;
  if (!weatherFetchCurrent(g_nx, g_ny, &tmpNow)) return false;

  static WeatherHourly tmpHourly[WEATHER_HOURLY_MAX];
  int tmpN = 0;
  if (!weatherFetchShortForecast(g_nx, g_ny, tmpHourly, WEATHER_HOURLY_MAX, &tmpN)) return false;

  g_now = tmpNow;
  for (int i = 0; i < tmpN; i++) g_hourly[i] = tmpHourly[i];
  g_hourlyN = tmpN;

  struct tm t;
  if (getLocalTime(&t)) {
    g_hourlyStart = selectHourlyStart(g_hourly, g_hourlyN, t);
    computeTodayLowHigh(g_hourly, g_hourlyN, t, g_todayLow, g_todayHigh);
    strftime(g_lastUpdStr, sizeof(g_lastUpdStr), "Last update %m/%d %H:%M:%S (%a)", &t);
  }
  return true;
}

// ---- Renderers --------------------------------------------------------------
static void renderStatusBar() {
  tft.fillRect(0, 0, CANVAS_W, 14, TFT_BLACK);

  uint8_t wifiCp = glyphForWifi(g_wifiConnected ? -55 : 0);
  u8f.setFont(StatusBar::ICON_FONT);
  u8f.setForegroundColor(g_wifiConnected ? StatusBar::ICON_COLOR : TFT_RED);
  u8f.setBackgroundColor(TFT_BLACK);
  u8f.setCursor(StatusBar::ICON_X, StatusBar::ICON_Y);
  u8f.write(wifiCp);

  u8f.setFont(StatusBar::TEXT_FONT);
  const char* label;
  uint16_t    labelColor;
  if (!g_wifiConnected)  { label = "No WiFi";          labelColor = TFT_RED; }
  else if (!g_fetchOk)   { label = "Connected  stale"; labelColor = TFT_YELLOW; }
  else                   { label = "Connected";        labelColor = StatusBar::TEXT_COLOR; }
  u8f.setForegroundColor(labelColor);
  u8f.setCursor(StatusBar::TEXT_X, StatusBar::TEXT_Y);
  u8f.print(label);

  u8f.setForegroundColor(StatusBar::LASTUPD_COLOR);
  int w = u8f.getUTF8Width(g_lastUpdStr);
  u8f.setCursor(CANVAS_W - w - 4, StatusBar::LASTUPD_Y);
  u8f.print(g_lastUpdStr);
}

static void renderBigTime() {
  // Right-align with a 15-px margin — pulls the time a hair to the left so the
  // gap between temperature and time is tighter, and guarantees the boundary
  // stroke at x=CANVAS_W-1 is never touched by our clear.
  u8f.setFont(Card::TIME_FONT);
  int tw = u8f.getUTF8Width(g_timeStr);
  constexpr int RIGHT_MARGIN = 15;
  int tx = CANVAS_W - RIGHT_MARGIN - tw;
  int clearX = (tx < Card::TIME_X) ? tx : Card::TIME_X;
  // clearWidth stops 1 px before the right edge to preserve the boundary line.
  tft.fillRect(clearX, Card::TIME_Y - 50, (CANVAS_W - 1) - clearX, 54, TFT_BLACK);
  u8f.setForegroundColor(Card::TIME_COLOR);
  u8f.setBackgroundColor(TFT_BLACK);
  u8f.setCursor(tx, Card::TIME_Y);
  u8f.print(g_timeStr);
}

static void renderCurrentCard(int nowHour) {
  tft.fillRect(0, 14, CANVAS_W, Card::DIVIDER_Y - 14, TFT_BLACK);

  int iconSky = (g_hourlyN > 0 ? g_hourly[g_hourlyStart].sky : 1);
  int iconPty = (g_hourlyN > 0 ? g_hourly[g_hourlyStart].pty : g_now.windDirection /*dummy*/);
  if (g_now.rainfall > 0)            iconPty = 1;     // override from ncst rainfall
  if (g_hourlyN > 0 && g_hourly[g_hourlyStart].pty) iconPty = g_hourly[g_hourlyStart].pty;
  auto gly = glyphForSkyPty(iconSky, iconPty, nowHour);
  if (gly.cp == GLYPH_SNOWFLAKE) {
    drawSnowflake(Card::ICON_X + 16, Card::ICON_Y - 16, 14, Card::ICON_COLOR);
  } else {
    u8f.setFont(Card::ICON_FONT);
    u8f.setForegroundColor(Card::ICON_COLOR);
    u8f.setBackgroundColor(TFT_BLACK);
    u8f.setCursor(Card::ICON_X, Card::ICON_Y);
    u8f.write(gly.cp);
  }

  char tempStr[8];
  snprintf(tempStr, sizeof(tempStr), "%.1f", g_now.temperature);
  u8f.setFont(Card::TEMP_FONT);
  u8f.setForegroundColor(Card::TEMP_COLOR);
  u8f.setBackgroundColor(TFT_BLACK);
  u8f.setCursor(Card::TEMP_X, Card::TEMP_Y);
  u8f.print(tempStr);

  u8f.setFont(Card::DEG_FONT);
  u8f.setCursor(Card::DEG_X, Card::DEG_Y);
  u8f.print("°");

  renderBigTime();

  // ---- Info line ----
  char minmaxStr[32], humidVal[8], windVal[8], rainVal[12];
  snprintf(minmaxStr, sizeof(minmaxStr), "Low %d / High %d",
           (int)roundf(g_todayLow), (int)roundf(g_todayHigh));
  snprintf(humidVal,  sizeof(humidVal),  "%.0f%%", g_now.humidity);
  snprintf(windVal,   sizeof(windVal),   "%.1f",   g_now.windSpeed);
  snprintf(rainVal,   sizeof(rainVal),   "%.0fmm", g_now.rainfall);
  const char* humidLbl = "Humidity ";
  const char* windLbl  = "Wind ";
  const char* dirLbl   = "Dir ";
  const char* rainLbl  = "Rain ";
  const char* dirVal   = compass16(g_now.windDirection);

  u8f.setFont(Card::INFO_FONT);
  const int gap = 8;
  const int arrowSpace = 14;

  int total =
      u8f.getUTF8Width(minmaxStr) + gap +
      u8f.getUTF8Width(humidLbl)  + u8f.getUTF8Width(humidVal) + gap +
      u8f.getUTF8Width(windLbl)   + u8f.getUTF8Width(windVal)  + gap +
      u8f.getUTF8Width(dirLbl)    + arrowSpace + u8f.getUTF8Width(dirVal) + gap +
      u8f.getUTF8Width(rainLbl)   + u8f.getUTF8Width(rainVal);

  int sx = (CANVAS_W - total) / 2;
  if (sx < 2) sx = 2;

  u8f.setBackgroundColor(TFT_BLACK);
  u8f.setForegroundColor(Card::MINMAX_COLOR);
  u8f.setCursor(sx, Card::INFO_Y); u8f.print(minmaxStr);
  sx += u8f.getUTF8Width(minmaxStr) + gap;

  u8f.setForegroundColor(Card::LABEL_COLOR); u8f.setCursor(sx, Card::INFO_Y); u8f.print(humidLbl);
  int w = u8f.getUTF8Width(humidLbl);
  u8f.setForegroundColor(Card::VALUE_COLOR); u8f.setCursor(sx + w, Card::INFO_Y); u8f.print(humidVal);
  sx += w + u8f.getUTF8Width(humidVal) + gap;

  u8f.setForegroundColor(Card::LABEL_COLOR); u8f.setCursor(sx, Card::INFO_Y); u8f.print(windLbl);
  w = u8f.getUTF8Width(windLbl);
  u8f.setForegroundColor(Card::VALUE_COLOR); u8f.setCursor(sx + w, Card::INFO_Y); u8f.print(windVal);
  sx += w + u8f.getUTF8Width(windVal) + gap;

  u8f.setForegroundColor(Card::LABEL_COLOR); u8f.setCursor(sx, Card::INFO_Y); u8f.print(dirLbl);
  w = u8f.getUTF8Width(dirLbl);
  drawWindArrow(sx + w + 6, Card::INFO_Y - 3, Card::ARROW_RADIUS, g_now.windDirection, Card::ARROW_COLOR);
  u8f.setForegroundColor(Card::VALUE_COLOR); u8f.setCursor(sx + w + arrowSpace, Card::INFO_Y); u8f.print(dirVal);
  sx += w + arrowSpace + u8f.getUTF8Width(dirVal) + gap;

  u8f.setForegroundColor(Card::LABEL_COLOR); u8f.setCursor(sx, Card::INFO_Y); u8f.print(rainLbl);
  w = u8f.getUTF8Width(rainLbl);
  u8f.setForegroundColor(Card::VALUE_COLOR); u8f.setCursor(sx + w, Card::INFO_Y); u8f.print(rainVal);

  hline(0, Card::DIVIDER_Y, CANVAS_W, 0x2104);
}

static void renderHourlyStrip(const struct tm& /*now*/) {
  tft.fillRect(0, Card::DIVIDER_Y + 1, CANVAS_W, CANVAS_H - Card::DIVIDER_Y - 1, TFT_BLACK);
  for (int i = 0; i < 14; i++) {
    int idx = g_hourlyStart + i;
    if (idx >= g_hourlyN) break;
    const WeatherHourly& h = g_hourly[idx];

    int col = i % Hourly::COLS;
    int row = i / Hourly::COLS;
    int cx = Hourly::START_X + col * Hourly::COL_W;
    int cy = (row == 0) ? Hourly::ROW1_Y : Hourly::ROW2_Y;

    // Label: "HH" normally, or "MM/DD" when crossing midnight into a new date.
    char label[8];
    if (h.fcstTime == "0000") {
      snprintf(label, sizeof(label), "%c%c/%c%c",
               h.fcstDate.charAt(4), h.fcstDate.charAt(5),
               h.fcstDate.charAt(6), h.fcstDate.charAt(7));
    } else {
      label[0] = h.fcstTime.charAt(0);
      label[1] = h.fcstTime.charAt(1);
      label[2] = '\0';
    }
    int hourInt = h.fcstTime.substring(0, 2).toInt();
    drawHourlyCell(cx, cy, label, hourInt, h.sky, h.pty,
                   (int)roundf(h.temperature), h.pop, h.humidity);
  }
}

// ============================================================================
// App state machine
// ============================================================================
static void enterWifiSetup();
static void enterLocationSearch();
static void enterWeather(bool doFetch = true);
static void enterSettings();
static void enterDisplaySettings();

static void renderWeatherFull() {
  tft.fillScreen(TFT_BLACK);
  struct tm tm = {};
  bool haveTime = getLocalTime(&tm);
  int nowHour = haveTime ? tm.tm_hour : 12;
  if (haveTime) strftime(g_timeStr, sizeof(g_timeStr), "%H:%M", &tm);
  g_wifiConnected = (WiFi.status() == WL_CONNECTED);
  renderStatusBar();
  renderCurrentCard(nowHour);
  renderHourlyStrip(tm);
  // Boundary last — section fillRect()s above would otherwise overwrite it
  if (SHOW_CANVAS_BOUNDARY) tft.drawRect(0, 0, CANVAS_W, CANVAS_H, Boundary::BOX_COLOR);
}

static void fetchWeatherAndRender() {
  if (fetchWeather()) {
    g_fetchOk = true;
    g_lastFetchAt = millis();
    struct tm dt; getLocalTime(&dt);
    Serial.printf("[fetch] %04d-%02d-%02d %02d:%02d  t=%.1f°C  hourlyN=%d start=%d\n",
                  1900+dt.tm_year, 1+dt.tm_mon, dt.tm_mday, dt.tm_hour, dt.tm_min,
                  g_now.temperature, g_hourlyN, g_hourlyStart);
  } else {
    g_fetchOk = false;
    Serial.println("[fetch] failed");
  }
  renderWeatherFull();
}

static void enterWifiSetup() {
  Serial.println("[state] → WIFI_SETUP");
  g_appState = AppState::WIFI_SETUP;
  wifiSetupOpen();
}

static void enterLocationSearch() {
  Serial.println("[state] → LOCATION_SEARCH");
  g_appState = AppState::LOCATION_SEARCH;
  locationSearchOpen();
}

static void enterWeather(bool doFetch) {
  Serial.printf("[state] → WEATHER (fetch=%d)\n", (int)doFetch);
  g_appState = AppState::WEATHER;
  g_weatherPrevDown = true;   // suppress an immediate spurious tap-to-settings
  if (hasLocation()) {
    loadLocation(g_nx, g_ny, g_locName);
  }
  if (doFetch) {
    if (!syncClock()) Serial.println("[state] NTP failed");
    fetchWeatherAndRender();
  } else {
    // Closing Settings without changing anything — just repaint from cache.
    renderWeatherFull();
  }
}

static void enterSettings() {
  Serial.println("[state] → SETTINGS");
  g_appState = AppState::SETTINGS;
  settingsOpen();
}

static void enterDisplaySettings() {
  Serial.println("[state] → DISPLAY_SETTINGS");
  g_appState = AppState::DISPLAY_SETTINGS;
  displaySettingsOpen();
}

// Is `h` inside the saved sleep window? start==end means 24h awake.
static bool isInSleepWindow(int h) {
  if (!g_sleep.enabled) return false;
  if (g_sleep.startH == g_sleep.endH) return false;
  if (g_sleep.startH < g_sleep.endH) return h >= g_sleep.startH && h < g_sleep.endH;
  return h >= g_sleep.startH || h < g_sleep.endH;   // wraps past midnight
}

static void applyBacklightForNow() {
  struct tm t;
  bool haveTime = getLocalTime(&t);
  int h = haveTime ? t.tm_hour : 12;
  bool asleep   = isInSleepWindow(h);
  bool waking   = (g_wakeUntilMs != 0 && (int32_t)(g_wakeUntilMs - millis()) > 0);
  bool shouldOn = !asleep || waking;
  if (shouldOn != g_backlightIsOn) {
    setBacklight(shouldOn);
    g_backlightIsOn = shouldOn;
    Serial.printf("[display] backlight %s (hour=%d asleep=%d waking=%d)\n",
                  shouldOn ? "ON" : "OFF", h, asleep, waking);
    // If we just came back on during a scheduled sleep, repaint so the cached
    // pixels are consistent (nothing actually changed in VRAM, but the user
    // expects a fresh look).
    if (shouldOn && g_appState == AppState::WEATHER) renderWeatherFull();
  }
}

// Called after a sub-screen closes; decides where to go next.
static void advanceAfterSubscreen() {
  if (WiFi.status() != WL_CONNECTED) {
    if (hasWifiCred() && connectWifiFromNvs()) {
      Serial.printf("[state] wifi back, ip=%s\n", WiFi.localIP().toString().c_str());
    } else {
      enterWifiSetup();
      return;
    }
  }
  if (!hasLocation()) { enterLocationSearch(); return; }
  enterWeather();
}

static void decideBootAndEnter() {
  if (!hasWifiCred()) { enterWifiSetup(); return; }
  Serial.println("[boot] connecting WiFi...");
  if (!connectWifiFromNvs()) { enterWifiSetup(); return; }
  Serial.printf("[boot] ip=%s\n", WiFi.localIP().toString().c_str());
  if (!hasLocation())        { enterLocationSearch(); return; }
  enterWeather();
}

static void weatherTick() {
  uint32_t now = millis();

  // ---- WiFi status watchdog ------------------------------------------------
  bool linkUp = (WiFi.status() == WL_CONNECTED);
  if (linkUp != g_wifiConnected) {
    g_wifiConnected = linkUp;
    Serial.printf("[wifi] link %s\n", linkUp ? "UP" : "DOWN");
    renderStatusBar();
    if (linkUp) {
      // fresh connection — refetch and reset backoff
      g_lastReconnectAt = 0;
      fetchWeatherAndRender();
    }
  }

  // While disconnected, try immediately (once) then every 15 min.
  if (!g_wifiConnected) {
    bool tryNow = (g_lastReconnectAt == 0)
               || (now - g_lastReconnectAt >= WIFI_RECONNECT_INTERVAL_MS);
    if (tryNow) {
      g_lastReconnectAt = now;
      Serial.println("[wifi] reconnect attempt");
      if (connectWifiFromNvs()) {
        g_wifiConnected = true;
        Serial.printf("[wifi] reconnected, ip=%s\n", WiFi.localIP().toString().c_str());
        renderStatusBar();
        g_lastReconnectAt = 0;
        fetchWeatherAndRender();
      } else {
        Serial.println("[wifi] reconnect failed — retry in 15min");
      }
    }
  }

  // ---- Clock tick ----------------------------------------------------------
  static uint32_t lastClock = 0;
  if (now - lastClock > 1000) {
    lastClock = now;
    struct tm tm;
    if (getLocalTime(&tm)) {
      char buf[8];
      strftime(buf, sizeof(buf), "%H:%M", &tm);
      if (strcmp(buf, g_timeStr) != 0) {
        strcpy(g_timeStr, buf);
        renderBigTime();
      }
      // Scheduled daily reboot at 00:00 and 12:00 KST
      if ((tm.tm_hour == 0 || tm.tm_hour == 12) && tm.tm_min == 0) {
        int key = tm.tm_mday * 100 + tm.tm_hour;
        if (key != g_lastRebootKey) {
          g_lastRebootKey = key;
          Serial.printf("[reboot] scheduled daily restart at %02d:%02d\n",
                        tm.tm_hour, tm.tm_min);
          delay(200);
          ESP.restart();
        }
      }
    }
  }

  // ---- 10-min weather refresh (only when link is up) -----------------------
  if (g_wifiConnected && g_lastFetchAt != 0 && now - g_lastFetchAt > WEATHER_REFRESH_MS) {
    Serial.println("[tick] 10-min auto-refresh");
    fetchWeatherAndRender();
  }

  // ---- Heap monitor --------------------------------------------------------
  if (now - g_lastHeapLogAt > HEAP_LOG_INTERVAL_MS) {
    g_lastHeapLogAt = now;
    Serial.printf("[heap] free=%u  min=%u  largestBlock=%u\n",
                  (unsigned)ESP.getFreeHeap(),
                  (unsigned)ESP.getMinFreeHeap(),
                  (unsigned)ESP.getMaxAllocHeap());
  }

  // ---- Sleep scheduler: decide backlight state --------------------------------
  applyBacklightForNow();

  // ---- Tap handling --------------------------------------------------------
  //   * While backlight is off: any tap wakes the display for WAKE_DURATION_MS
  //     but does NOT also open settings (that would be too easy to hit by
  //     accident).
  //   * While awake: any tap extends the wake timer; a tap below the status
  //     bar opens settings.
  uint16_t tx, ty;
  bool down = touchRead(&tx, &ty);
  if (down && !g_weatherPrevDown) {
    g_wakeUntilMs = millis() + WAKE_DURATION_MS;   // any tap refreshes wake
    if (!g_backlightIsOn) {
      // Just wake — swallow this tap
      applyBacklightForNow();
      g_weatherPrevDown = down;
      return;
    }
    if (ty > 16) {
      g_weatherPrevDown = down;
      enterSettings();
      return;
    }
  }
  g_weatherPrevDown = down;
}

// ============================================================================
// Setup / Loop
// ============================================================================
void setup() {
  Serial.begin(115200);
  delay(200);
  displayInit();

  u8f.begin(tft);
  u8f.setFontMode(1);
  u8f.setFontDirection(0);
  u8f.setBackgroundColor(TFT_BLACK);

  Serial.printf("tft.width()=%d tft.height()=%d\n", tft.width(), tft.height());

  if (FORCE_RECALIBRATE) touchClearCalibration();
  if (!touchInit()) {
    Serial.println("No touch calibration stored — running calibration flow");
    touchCalibrateAndSave();
  } else {
    Serial.println("Touch calibration loaded from NVS");
  }

  // Load saved display-sleep schedule (defaults to disabled 22-6).
  if (loadDisplaySleep(g_sleep)) {
    Serial.printf("[display] schedule: enabled=%d %02d:00-%02d:00\n",
                  (int)g_sleep.enabled, g_sleep.startH, g_sleep.endH);
  }

  decideBootAndEnter();
}

void loop() {
  switch (g_appState) {
    case AppState::WIFI_SETUP: {
      WsResult r = wifiSetupPoll();
      if (r != WsResult::NONE) advanceAfterSubscreen();
      break;
    }
    case AppState::LOCATION_SEARCH: {
      LsResult r = locationSearchPoll();
      if (r != LsResult::NONE) advanceAfterSubscreen();
      break;
    }
    case AppState::WEATHER: {
      weatherTick();
      break;
    }
    case AppState::SETTINGS: {
      SettingsResult r = settingsPoll();
      if (r == SettingsResult::CLOSED)                   enterWeather(false);
      else if (r == SettingsResult::WIFI_REQUESTED)      enterWifiSetup();
      else if (r == SettingsResult::LOCATION_REQUESTED)  enterLocationSearch();
      else if (r == SettingsResult::DISPLAY_REQUESTED)   enterDisplaySettings();
      break;
    }
    case AppState::DISPLAY_SETTINGS: {
      DsResult r = displaySettingsPoll();
      if (r == DsResult::SAVED) {
        loadDisplaySleep(g_sleep);
        g_wakeUntilMs = millis() + WAKE_DURATION_MS;     // grace after save
        enterWeather(false);
      } else if (r == DsResult::CANCELLED) {
        enterWeather(false);
      }
      break;
    }
    case AppState::BOOT:
    default:
      break;
  }
  delay(10);
}
