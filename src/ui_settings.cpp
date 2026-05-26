#include "ui_settings.hpp"
#include "ui_touch.hpp"
#include "data_prefs.hpp"
#include <Arduino.h>
#include <WiFi.h>
#include <TFT_eSPI.h>
#include <U8g2_for_TFT_eSPI.h>

extern TFT_eSPI          tft;
extern U8g2_for_TFT_eSPI u8f;

namespace {
  constexpr int SCREEN_W     = 320;
  constexpr int SCREEN_H     = 240;
  constexpr int TITLE_H      = 24;

  // Three rows, each the whole "Change" affordance.
  constexpr int ROW_H    = 56;
  constexpr int ROW_Y[3] = { 30, 30 + ROW_H + 5, 30 + 2 * (ROW_H + 5) };
  constexpr int ROW_X    = 10;
  constexpr int ROW_W    = SCREEN_W - 20;

  constexpr uint16_t C_BG        = TFT_BLACK;
  constexpr uint16_t C_TITLE_BG  = 0x18E3;
  constexpr uint16_t C_ROW_BG    = 0x1082;
  constexpr uint16_t C_ROW_HL    = 0x4208;
  constexpr uint16_t C_TEXT      = TFT_WHITE;
  constexpr uint16_t C_DIM       = 0xAD75;
  constexpr uint16_t C_LABEL     = TFT_CYAN;
  constexpr uint16_t C_BTN       = 0x2945;
  constexpr uint16_t C_BTN_CANCEL= 0x6000;

  SettingsResult s_result   = SettingsResult::NONE;
  bool           s_open     = false;
  bool           s_prevDown = false;

  void drawTitleBar() {
    tft.fillRect(0, 0, SCREEN_W, TITLE_H, C_TITLE_BG);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(C_TITLE_BG);
    u8f.setCursor(8, 16);
    u8f.print("Settings");

    // Close (X) top-right — returns to weather.
    tft.fillRect(SCREEN_W - 28, 3, 26, 18, C_BTN_CANCEL);
    u8f.setBackgroundColor(C_BTN_CANCEL);
    u8f.setCursor(SCREEN_W - 20, 16);
    u8f.print("X");
  }

  bool hitCloseX(int tx, int ty) {
    return tx >= SCREEN_W - 28 && ty < TITLE_H;
  }

  void drawRow(int slot, const char* label, const String& current, const char* cta) {
    int y = ROW_Y[slot];
    tft.fillRect(ROW_X, y, ROW_W, ROW_H, C_ROW_BG);
    tft.drawRect(ROW_X, y, ROW_W, ROW_H, C_ROW_HL);

    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_LABEL);
    u8f.setBackgroundColor(C_ROW_BG);
    u8f.setCursor(ROW_X + 10, y + 16);
    u8f.print(label);

    u8f.setFont(u8g2_font_unifont_t_korean2);
    u8f.setForegroundColor(C_TEXT);
    u8f.setCursor(ROW_X + 10, y + 36);
    u8f.print(current.length() == 0 ? "(not set)" : current);

    // CTA button bottom-right inside the row
    int btnW = 70, btnH = 20;
    int bx = ROW_X + ROW_W - btnW - 6;
    int by = y + ROW_H - btnH - 6;
    tft.fillRect(bx, by, btnW, btnH, C_BTN);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(C_BTN);
    int cw = u8f.getUTF8Width(cta);
    u8f.setCursor(bx + (btnW - cw) / 2, by + btnH - 6);
    u8f.print(cta);
  }

  bool hitRow(int slot, int tx, int ty) {
    int y = ROW_Y[slot];
    return tx >= ROW_X && tx <= ROW_X + ROW_W
        && ty >= y    && ty <= y + ROW_H;
  }

  void flashRow(int slot) {
    int y = ROW_Y[slot];
    tft.drawRect(ROW_X,     y,     ROW_W,     ROW_H,     TFT_WHITE);
    tft.drawRect(ROW_X + 1, y + 1, ROW_W - 2, ROW_H - 2, TFT_WHITE);
    delay(90);
  }

  String currentWifi() {
    if (WiFi.status() == WL_CONNECTED) return WiFi.SSID();
    String ssid, pass;
    if (loadWifiCred(ssid, pass)) return ssid + "  (disconnected)";
    return "";
  }

  String currentLocation() {
    int nx, ny; String name;
    if (loadLocation(nx, ny, name)) return name;
    return "";
  }

  String currentDisplaySchedule() {
    DisplaySleep d;
    if (!loadDisplaySleep(d) || !d.enabled) return String("Always on");
    char buf[32];
    snprintf(buf, sizeof(buf), "Sleep %02d:00 - %02d:00", d.startH, d.endH);
    return String(buf);
  }

  void renderAll() {
    tft.fillScreen(C_BG);
    drawTitleBar();
    drawRow(0, "WIFI",     currentWifi(),           "Change");
    drawRow(1, "LOCATION", currentLocation(),       "Change");
    drawRow(2, "DISPLAY",  currentDisplaySchedule(), "Change");

    u8f.setFont(u8g2_font_5x8_tr);
    u8f.setForegroundColor(C_DIM);
    u8f.setBackgroundColor(C_BG);
    const char* hint = "Tap X to close";
    int w = u8f.getUTF8Width(hint);
    u8f.setCursor((SCREEN_W - w) / 2, SCREEN_H - 6);
    u8f.print(hint);
  }
}

void settingsOpen() {
  touchWaitRelease();                 // don't fire on the tap that opened us
  s_result = SettingsResult::NONE;
  s_prevDown = false;
  s_open = true;
  renderAll();
}

SettingsResult settingsPoll() {
  if (!s_open) return s_result;

  uint16_t tx, ty;
  bool down = touchRead(&tx, &ty);
  bool edge = down && !s_prevDown;
  s_prevDown = down;

  if (!edge) return SettingsResult::NONE;

  if (hitCloseX(tx, ty)) {
    s_result = SettingsResult::CLOSED;
    s_open = false;
    return s_result;
  }
  if (hitRow(0, tx, ty)) {
    flashRow(0);
    s_result = SettingsResult::WIFI_REQUESTED;
    s_open = false;
    return s_result;
  }
  if (hitRow(1, tx, ty)) {
    flashRow(1);
    s_result = SettingsResult::LOCATION_REQUESTED;
    s_open = false;
    return s_result;
  }
  if (hitRow(2, tx, ty)) {
    flashRow(2);
    s_result = SettingsResult::DISPLAY_REQUESTED;
    s_open = false;
    return s_result;
  }
  return SettingsResult::NONE;
}
