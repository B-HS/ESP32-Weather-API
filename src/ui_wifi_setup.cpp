#include "ui_wifi_setup.hpp"
#include "ui_touch.hpp"
#include "ui_keyboard.hpp"
#include "net_wifi.hpp"
#include "data_prefs.hpp"
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <U8g2_for_TFT_eSPI.h>

extern TFT_eSPI          tft;
extern U8g2_for_TFT_eSPI u8f;

namespace {
  // ==========================================================================
  // Screen layout
  // ==========================================================================
  constexpr int SCREEN_W     = 320;
  constexpr int SCREEN_H     = 240;

  constexpr int TITLE_H      = 20;
  constexpr int LIST_TOP     = 22;
  constexpr int ROW_H        = 28;
  constexpr int ROWS_PER_PG  = 6;
  constexpr int LIST_BOT     = LIST_TOP + ROW_H * ROWS_PER_PG;   // 22+168 = 190
  constexpr int NAV_Y        = 200;
  constexpr int NAV_H        = 40;

  constexpr uint16_t C_BG        = TFT_BLACK;
  constexpr uint16_t C_TITLE_FG  = TFT_WHITE;
  constexpr uint16_t C_ROW_BG    = 0x18E3;
  constexpr uint16_t C_ROW_BG2   = 0x1082;
  constexpr uint16_t C_ROW_HL    = 0x4208;
  constexpr uint16_t C_TEXT      = TFT_WHITE;
  constexpr uint16_t C_DIM       = 0x8410;
  constexpr uint16_t C_LOCK      = 0xFFE0;   // yellow
  constexpr uint16_t C_BTN       = 0x2945;
  constexpr uint16_t C_BTN_CANCEL= 0x6000;
  constexpr uint16_t C_BTN_OK    = 0x0400;

  enum State : uint8_t {
    ST_BOOT,
    ST_SCANNING,
    ST_LIST,
    ST_PASSWORD,
    ST_CONNECTING,
    ST_SUCCESS,
    ST_FAILED,
    ST_CLOSED,
  };

  State        s_state     = ST_BOOT;
  WsResult     s_result    = WsResult::NONE;
  int          s_page      = 0;
  int          s_apCount   = 0;
  int          s_selectedIdx = -1;
  String       s_selectedSsid;
  uint8_t      s_selectedEnc = 0;
  String       s_pendingPass;
  uint32_t     s_stateEnter = 0;
  bool         s_prevDown  = false;

  // Cached list entries (SSIDs copied so sort/filter is stable)
  struct Row { String ssid; int32_t rssi; uint8_t enc; };
  static constexpr int MAX_APS = 30;
  Row          s_rows[MAX_APS];
  int          s_rowsN = 0;

  // ==========================================================================
  // Rendering helpers
  // ==========================================================================
  void drawTitleBar(const char* title) {
    tft.fillRect(0, 0, SCREEN_W, TITLE_H, C_ROW_BG);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TITLE_FG);
    u8f.setBackgroundColor(C_ROW_BG);
    u8f.setCursor(8, 14);
    u8f.print(title);

    // Top-right X (cancel) button
    tft.fillRect(SCREEN_W - 24, 2, 22, 16, C_BTN_CANCEL);
    u8f.setBackgroundColor(C_BTN_CANCEL);
    u8f.setCursor(SCREEN_W - 17, 14);
    u8f.print("X");
  }

  bool hitCancelX(int tx, int ty) {
    return tx >= SCREEN_W - 24 && ty < TITLE_H;
  }

  void drawSignalBars(int x, int y, int32_t rssi, uint16_t c) {
    // Map RSSI (-30 strong, -90 weak) to 0..4 bars.
    int bars = 0;
    if      (rssi > -60) bars = 4;
    else if (rssi > -70) bars = 3;
    else if (rssi > -80) bars = 2;
    else if (rssi > -90) bars = 1;
    for (int i = 0; i < 4; i++) {
      int h = 3 + i * 3;
      uint16_t col = (i < bars) ? c : C_DIM;
      tft.fillRect(x + i * 5, y + 12 - h, 3, h, col);
    }
  }

  void drawLockIcon(int x, int y, uint16_t c) {
    // 12×14 simple padlock
    tft.drawRoundRect(x, y + 4, 12, 10, 2, c);
    tft.drawLine(x + 2, y + 5, x + 2, y + 1, c);
    tft.drawLine(x + 2, y + 1, x + 9, y + 1, c);
    tft.drawLine(x + 9, y + 1, x + 9, y + 5, c);
    tft.fillRect(x + 5, y + 8, 2, 4, c);
  }

  void drawApRow(int slot, const Row& r, bool highlight) {
    int y = LIST_TOP + slot * ROW_H;
    uint16_t bg = highlight ? C_ROW_HL : ((slot & 1) ? C_ROW_BG2 : C_ROW_BG);
    tft.fillRect(0, y, SCREEN_W, ROW_H - 1, bg);

    drawSignalBars(8, y + 4, r.rssi, TFT_GREEN);

    u8f.setFont(u8g2_font_unifont_t_korean2);   // SSIDs can be Korean or ASCII
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(bg);
    u8f.setCursor(38, y + 18);
    u8f.print(r.ssid);

    if (!wifiIsOpenEnc(r.enc)) drawLockIcon(SCREEN_W - 22, y + 6, C_LOCK);
  }

  void drawNavBar(int totalPages) {
    tft.fillRect(0, NAV_Y, SCREEN_W, NAV_H, C_ROW_BG);
    tft.drawFastHLine(0, NAV_Y, SCREEN_W, C_ROW_HL);

    // [< Prev] [Page X/N] [Next >] [Rescan]
    // 4 equal buttons @ 80 wide
    const int BW = 80;
    const char* lbls[4] = {"<", "", ">", "Scan"};
    char mid[16];
    snprintf(mid, sizeof(mid), "%d/%d", s_page + 1, totalPages);
    lbls[1] = mid;

    for (int i = 0; i < 4; i++) {
      int bx = i * BW;
      uint16_t btnBg = (i == 3) ? C_BTN_OK : C_BTN;
      tft.fillRect(bx + 2, NAV_Y + 4, BW - 4, NAV_H - 8, btnBg);
      u8f.setFont(u8g2_font_profont15_tr);
      u8f.setForegroundColor(C_TITLE_FG);
      u8f.setBackgroundColor(btnBg);
      int lw = u8f.getUTF8Width(lbls[i]);
      u8f.setCursor(bx + (BW - lw) / 2, NAV_Y + NAV_H / 2 + 5);
      u8f.print(lbls[i]);
    }
  }

  void renderList() {
    tft.fillRect(0, TITLE_H, SCREEN_W, SCREEN_H - TITLE_H, C_BG);
    drawTitleBar("WiFi Setup");

    int start = s_page * ROWS_PER_PG;
    for (int i = 0; i < ROWS_PER_PG; i++) {
      int idx = start + i;
      if (idx >= s_rowsN) {
        tft.fillRect(0, LIST_TOP + i * ROW_H, SCREEN_W, ROW_H - 1, C_BG);
      } else {
        drawApRow(i, s_rows[idx], false);
      }
    }

    int totalPages = (s_rowsN + ROWS_PER_PG - 1) / ROWS_PER_PG;
    if (totalPages < 1) totalPages = 1;
    drawNavBar(totalPages);
  }

  void renderStatus(const char* title, const char* msg, uint16_t color) {
    tft.fillScreen(C_BG);
    drawTitleBar(title);

    u8f.setFont(u8g2_font_helvR14_tr);
    u8f.setForegroundColor(color);
    u8f.setBackgroundColor(C_BG);
    int mw = u8f.getUTF8Width(msg);
    u8f.setCursor((SCREEN_W - mw) / 2, 120);
    u8f.print(msg);

    if (s_selectedSsid.length() > 0) {
      u8f.setFont(u8g2_font_unifont_t_korean2);
      u8f.setForegroundColor(TFT_LIGHTGREY);
      u8f.setBackgroundColor(C_BG);
      int sw = u8f.getUTF8Width(s_selectedSsid.c_str());
      u8f.setCursor((SCREEN_W - sw) / 2, 150);
      u8f.print(s_selectedSsid);
    }
  }

  // ==========================================================================
  // AP list population + sort
  // ==========================================================================
  void captureApList() {
    int n = wifiScanCount();
    if (n < 0) { s_rowsN = 0; return; }
    if (n > MAX_APS) n = MAX_APS;
    s_rowsN = 0;
    for (int i = 0; i < n; i++) {
      ApInfo a = wifiScanResult(i);
      if (a.ssid.length() == 0) continue;
      s_rows[s_rowsN].ssid = a.ssid;
      s_rows[s_rowsN].rssi = a.rssi;
      s_rows[s_rowsN].enc  = a.encType;
      s_rowsN++;
    }
    // sort by rssi desc (simple insertion sort — MAX_APS is small)
    for (int i = 1; i < s_rowsN; i++) {
      Row v = s_rows[i]; int j = i - 1;
      while (j >= 0 && s_rows[j].rssi < v.rssi) {
        s_rows[j + 1] = s_rows[j]; j--;
      }
      s_rows[j + 1] = v;
    }
  }

  // ==========================================================================
  // State helpers
  // ==========================================================================
  void enter(State s) {
    s_state = s;
    s_stateEnter = millis();
  }

  void beginScan() {
    renderStatus("WiFi Setup", "Scanning networks...", TFT_CYAN);
    wifiScanClear();
    wifiStartScan();
    enter(ST_SCANNING);
  }

  void tryConnect() {
    renderStatus("Connecting", "...", TFT_CYAN);
    wifiConnectBegin(s_selectedSsid, s_pendingPass);
    enter(ST_CONNECTING);
  }
}

// ============================================================================
// Public API
// ============================================================================
void wifiSetupOpen() {
  touchWaitRelease();
  s_result = WsResult::NONE;
  s_page = 0;
  s_rowsN = 0;
  s_selectedIdx = -1;
  s_selectedSsid = "";
  s_pendingPass = "";
  s_prevDown = false;

  wifiBegin();
  beginScan();
}

WsResult wifiSetupPoll() {
  uint16_t tx, ty;
  bool down = touchRead(&tx, &ty);
  bool edge = down && !s_prevDown;
  s_prevDown = down;

  switch (s_state) {
    case ST_SCANNING: {
      int n = wifiScanCount();
      if (n == WIFI_SCAN_RUNNING) {
        // pulse a simple spinner dot
        int phase = (millis() / 200) % 4;
        tft.fillRect(SCREEN_W / 2 - 16, 160, 32, 8, C_BG);
        for (int i = 0; i < 4; i++) {
          tft.fillCircle(SCREEN_W / 2 - 12 + i * 8, 164, 3,
                         i == phase ? TFT_CYAN : C_DIM);
        }
        if (edge && hitCancelX(tx, ty)) {
          s_result = WsResult::CANCELLED;
          enter(ST_CLOSED);
        }
        return WsResult::NONE;
      }
      if (n < 0) {
        renderStatus("WiFi Setup", "Scan failed. Tap to retry.", TFT_RED);
        enter(ST_FAILED);
        return WsResult::NONE;
      }
      // scan complete
      captureApList();
      if (s_rowsN == 0) {
        renderStatus("WiFi Setup", "No networks found. Tap to rescan.", TFT_YELLOW);
        enter(ST_FAILED);
        return WsResult::NONE;
      }
      enter(ST_LIST);
      renderList();
      return WsResult::NONE;
    }

    case ST_LIST: {
      if (!edge) return WsResult::NONE;
      if (hitCancelX(tx, ty)) {
        s_result = WsResult::CANCELLED;
        enter(ST_CLOSED);
        return WsResult::NONE;
      }

      // Nav bar
      if (ty >= NAV_Y) {
        int totalPages = (s_rowsN + ROWS_PER_PG - 1) / ROWS_PER_PG;
        if (totalPages < 1) totalPages = 1;
        int btn = tx / 80;      // 0..3
        if (btn == 0 && s_page > 0)                 { s_page--; renderList(); }
        else if (btn == 2 && s_page < totalPages-1) { s_page++; renderList(); }
        else if (btn == 3)                          { beginScan(); }
        return WsResult::NONE;
      }

      // Row tap
      if (ty >= LIST_TOP && ty < LIST_BOT) {
        int slot = (ty - LIST_TOP) / ROW_H;
        int idx  = s_page * ROWS_PER_PG + slot;
        if (idx >= 0 && idx < s_rowsN) {
          // Highlight tapped row briefly
          drawApRow(slot, s_rows[idx], true);
          delay(100);
          s_selectedIdx  = idx;
          s_selectedSsid = s_rows[idx].ssid;
          s_selectedEnc  = s_rows[idx].enc;
          if (wifiIsOpenEnc(s_selectedEnc)) {
            s_pendingPass = "";
            tryConnect();
          } else {
            String prompt = "Password for " + s_selectedSsid;
            keyboardOpen(prompt.c_str(), 63, KbMode::ASCII);
            enter(ST_PASSWORD);
          }
        }
      }
      return WsResult::NONE;
    }

    case ST_PASSWORD: {
      KbResult kr = keyboardPoll();
      if (kr == KbResult::SUBMITTED) {
        s_pendingPass = String(keyboardBuffer());
        tryConnect();
      } else if (kr == KbResult::CANCELLED) {
        enter(ST_LIST);
        renderList();
      }
      return WsResult::NONE;
    }

    case ST_CONNECTING: {
      // Spinner pulse
      int phase = (millis() / 200) % 4;
      tft.fillRect(SCREEN_W / 2 - 16, 160, 32, 8, C_BG);
      for (int i = 0; i < 4; i++) {
        tft.fillCircle(SCREEN_W / 2 - 12 + i * 8, 164, 3,
                       i == phase ? TFT_CYAN : C_DIM);
      }

      wl_status_t w = wifiStatus();
      uint32_t elapsed = millis() - s_stateEnter;

      if (w == WL_CONNECTED) {
        saveWifiCred(s_selectedSsid, s_pendingPass);
        Serial.printf("[WiFi] OK ssid=%s ip=%s gw=%s rssi=%d\n",
                      WiFi.SSID().c_str(),
                      WiFi.localIP().toString().c_str(),
                      WiFi.gatewayIP().toString().c_str(),
                      WiFi.RSSI());
        renderStatus("Connected", "Saved. Returning...", TFT_GREEN);
        enter(ST_SUCCESS);
      } else if (w == WL_CONNECT_FAILED || w == WL_NO_SSID_AVAIL) {
        renderStatus("Failed", "Check password. Tap to retry.", TFT_RED);
        enter(ST_FAILED);
      } else if (elapsed > 15000) {
        wifiDisconnect();
        renderStatus("Failed", "Timed out. Tap to retry.", TFT_RED);
        enter(ST_FAILED);
      }

      if (edge && hitCancelX(tx, ty)) {
        wifiDisconnect();
        s_result = WsResult::CANCELLED;
        enter(ST_CLOSED);
      }
      return WsResult::NONE;
    }

    case ST_SUCCESS: {
      if (millis() - s_stateEnter > 1200) {
        s_result = WsResult::CONNECTED;
        enter(ST_CLOSED);
      }
      return WsResult::NONE;
    }

    case ST_FAILED: {
      if (edge) {
        if (hitCancelX(tx, ty)) {
          s_result = WsResult::CANCELLED;
          enter(ST_CLOSED);
          return WsResult::NONE;
        }
        // Any tap elsewhere: re-scan and go back to list
        beginScan();
      }
      return WsResult::NONE;
    }

    case ST_CLOSED:
      return s_result;

    case ST_BOOT:
    default:
      return WsResult::NONE;
  }
}
