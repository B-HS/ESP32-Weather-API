#include "ui_display_settings.hpp"
#include "ui_touch.hpp"
#include "data_prefs.hpp"
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <U8g2_for_TFT_eSPI.h>

extern TFT_eSPI          tft;
extern U8g2_for_TFT_eSPI u8f;

namespace {
  constexpr int SCREEN_W = 320;
  constexpr int SCREEN_H = 240;
  constexpr int TITLE_H  = 24;

  constexpr uint16_t C_BG        = TFT_BLACK;
  constexpr uint16_t C_TITLE_BG  = 0x18E3;
  constexpr uint16_t C_ROW_BG    = 0x1082;
  constexpr uint16_t C_TEXT      = TFT_WHITE;
  constexpr uint16_t C_LABEL     = TFT_CYAN;
  constexpr uint16_t C_DIM       = 0xAD75;
  constexpr uint16_t C_BTN       = 0x2945;
  constexpr uint16_t C_BTN_OK    = 0x0400;
  constexpr uint16_t C_BTN_CANCEL= 0x6000;
  constexpr uint16_t C_ROW_BORDER= 0x4208;

  // Row geometry
  constexpr int ROW_X     = 8;
  constexpr int ROW_W     = SCREEN_W - 16;
  constexpr int ROW_H     = 42;
  constexpr int ROW_GAP   = 4;

  // Rows stacked starting at y=30
  constexpr int ROW_Y[3]  = { 30, 30 + ROW_H + ROW_GAP, 30 + 2 * (ROW_H + ROW_GAP) };

  // Stepper/toggle button bounding boxes inside each row
  constexpr int BTN_MINUS_X = ROW_X + ROW_W - 90;
  constexpr int BTN_MINUS_W = 40;
  constexpr int BTN_PLUS_X  = ROW_X + ROW_W - 45;
  constexpr int BTN_PLUS_W  = 40;
  constexpr int BTN_Y_OFF   = 5;
  constexpr int BTN_H       = 32;

  // Footer buttons
  constexpr int FOOT_Y      = 186;
  constexpr int FOOT_H      = 42;
  constexpr int FOOT_BTN_W  = (SCREEN_W - 24) / 2;
  constexpr int FOOT_CANCEL_X = 8;
  constexpr int FOOT_SAVE_X   = SCREEN_W - FOOT_BTN_W - 8;

  DsResult s_result     = DsResult::NONE;
  bool     s_open       = false;
  bool     s_prevDown   = false;
  bool     s_enabled    = false;
  int      s_startH     = 22;
  int      s_endH       = 6;

  void drawTitleBar() {
    tft.fillRect(0, 0, SCREEN_W, TITLE_H, C_TITLE_BG);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(C_TITLE_BG);
    u8f.setCursor(8, 16);
    u8f.print("Display Schedule");

    tft.fillRect(SCREEN_W - 28, 3, 26, 18, C_BTN_CANCEL);
    u8f.setBackgroundColor(C_BTN_CANCEL);
    u8f.setCursor(SCREEN_W - 20, 16);
    u8f.print("X");
  }
  bool hitCloseX(int tx, int ty) { return tx >= SCREEN_W - 28 && ty < TITLE_H; }

  // ---------------------------------------------------------------------------
  // Row drawing — three flavors share the same frame
  // ---------------------------------------------------------------------------
  void drawRowFrame(int rowIdx, const char* label) {
    int y = ROW_Y[rowIdx];
    tft.fillRect(ROW_X, y, ROW_W, ROW_H, C_ROW_BG);
    tft.drawRect(ROW_X, y, ROW_W, ROW_H, C_ROW_BORDER);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_LABEL);
    u8f.setBackgroundColor(C_ROW_BG);
    u8f.setCursor(ROW_X + 10, y + 26);
    u8f.print(label);
  }

  void drawStepper(int rowIdx, int hour) {
    int y = ROW_Y[rowIdx];
    // value (HH:00)
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:00", hour);
    u8f.setFont(u8g2_font_helvR14_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(C_ROW_BG);
    int vx = ROW_X + 130;
    u8f.setCursor(vx, y + 27);
    u8f.print(buf);

    // [-] button
    tft.fillRect(BTN_MINUS_X, y + BTN_Y_OFF, BTN_MINUS_W, BTN_H, C_BTN);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(C_BTN);
    u8f.setCursor(BTN_MINUS_X + BTN_MINUS_W / 2 - 3, y + BTN_Y_OFF + BTN_H / 2 + 5);
    u8f.print("-");

    // [+] button
    tft.fillRect(BTN_PLUS_X, y + BTN_Y_OFF, BTN_PLUS_W, BTN_H, C_BTN);
    u8f.setBackgroundColor(C_BTN);
    u8f.setCursor(BTN_PLUS_X + BTN_PLUS_W / 2 - 3, y + BTN_Y_OFF + BTN_H / 2 + 5);
    u8f.print("+");
  }

  void drawToggle(int rowIdx, bool on) {
    int y = ROW_Y[rowIdx];
    // Toggle pill
    uint16_t pillBg = on ? C_BTN_OK : C_BTN_CANCEL;
    int pillX = BTN_MINUS_X;
    int pillW = BTN_PLUS_X + BTN_PLUS_W - BTN_MINUS_X;
    tft.fillRect(pillX, y + BTN_Y_OFF, pillW, BTN_H, pillBg);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(pillBg);
    const char* txt = on ? "ON" : "OFF";
    int tw = u8f.getUTF8Width(txt);
    u8f.setCursor(pillX + (pillW - tw) / 2, y + BTN_Y_OFF + BTN_H / 2 + 5);
    u8f.print(txt);
  }

  void drawFooter() {
    // Cancel (red)
    tft.fillRect(FOOT_CANCEL_X, FOOT_Y, FOOT_BTN_W, FOOT_H, C_BTN_CANCEL);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(C_BTN_CANCEL);
    const char* c1 = "Cancel";
    int w1 = u8f.getUTF8Width(c1);
    u8f.setCursor(FOOT_CANCEL_X + (FOOT_BTN_W - w1) / 2, FOOT_Y + FOOT_H / 2 + 5);
    u8f.print(c1);

    // Save (green)
    tft.fillRect(FOOT_SAVE_X, FOOT_Y, FOOT_BTN_W, FOOT_H, C_BTN_OK);
    u8f.setBackgroundColor(C_BTN_OK);
    const char* c2 = "Save";
    int w2 = u8f.getUTF8Width(c2);
    u8f.setCursor(FOOT_SAVE_X + (FOOT_BTN_W - w2) / 2, FOOT_Y + FOOT_H / 2 + 5);
    u8f.print(c2);
  }

  void renderRows() {
    drawRowFrame(0, "Sleep Start"); drawStepper(0, s_startH);
    drawRowFrame(1, "Sleep End");   drawStepper(1, s_endH);
    drawRowFrame(2, "Enabled");     drawToggle(2, s_enabled);
  }

  void renderAll() {
    tft.fillScreen(C_BG);
    drawTitleBar();
    renderRows();
    drawFooter();
  }

  // ---- Hit tests ------------------------------------------------------------
  bool hitStepperMinus(int rowIdx, int tx, int ty) {
    int y = ROW_Y[rowIdx];
    return tx >= BTN_MINUS_X && tx < BTN_MINUS_X + BTN_MINUS_W
        && ty >= y + BTN_Y_OFF && ty < y + BTN_Y_OFF + BTN_H;
  }
  bool hitStepperPlus(int rowIdx, int tx, int ty) {
    int y = ROW_Y[rowIdx];
    return tx >= BTN_PLUS_X && tx < BTN_PLUS_X + BTN_PLUS_W
        && ty >= y + BTN_Y_OFF && ty < y + BTN_Y_OFF + BTN_H;
  }
  bool hitTogglePill(int rowIdx, int tx, int ty) {
    int y = ROW_Y[rowIdx];
    int pillX = BTN_MINUS_X;
    int pillW = BTN_PLUS_X + BTN_PLUS_W - BTN_MINUS_X;
    return tx >= pillX && tx < pillX + pillW
        && ty >= y + BTN_Y_OFF && ty < y + BTN_Y_OFF + BTN_H;
  }
  bool hitCancel(int tx, int ty) {
    return tx >= FOOT_CANCEL_X && tx < FOOT_CANCEL_X + FOOT_BTN_W
        && ty >= FOOT_Y && ty < FOOT_Y + FOOT_H;
  }
  bool hitSave(int tx, int ty) {
    return tx >= FOOT_SAVE_X && tx < FOOT_SAVE_X + FOOT_BTN_W
        && ty >= FOOT_Y && ty < FOOT_Y + FOOT_H;
  }
}

void displaySettingsOpen() {
  touchWaitRelease();

  DisplaySleep cur;
  if (loadDisplaySleep(cur)) {
    s_enabled = cur.enabled;
    s_startH  = cur.startH;
    s_endH    = cur.endH;
  } else {
    s_enabled = false;
    s_startH  = 22;
    s_endH    = 6;
  }
  s_result = DsResult::NONE;
  s_prevDown = false;
  s_open = true;
  renderAll();
}

DsResult displaySettingsPoll() {
  if (!s_open) return s_result;

  uint16_t tx, ty;
  bool down = touchRead(&tx, &ty);
  bool edge = down && !s_prevDown;
  s_prevDown = down;
  if (!edge) return DsResult::NONE;

  if (hitCloseX(tx, ty) || hitCancel(tx, ty)) {
    s_result = DsResult::CANCELLED;
    s_open = false;
    return s_result;
  }
  if (hitSave(tx, ty)) {
    DisplaySleep d = { s_enabled, (uint8_t)s_startH, (uint8_t)s_endH };
    saveDisplaySleep(d);
    Serial.printf("[display] saved enabled=%d start=%d end=%d\n",
                  (int)d.enabled, d.startH, d.endH);
    s_result = DsResult::SAVED;
    s_open = false;
    return s_result;
  }

  // Row 0 Sleep Start
  if (hitStepperMinus(0, tx, ty)) { s_startH = (s_startH + 23) % 24; drawRowFrame(0,"Sleep Start"); drawStepper(0,s_startH); }
  else if (hitStepperPlus(0, tx, ty)) { s_startH = (s_startH + 1) % 24; drawRowFrame(0,"Sleep Start"); drawStepper(0,s_startH); }
  // Row 1 Sleep End
  else if (hitStepperMinus(1, tx, ty)) { s_endH = (s_endH + 23) % 24; drawRowFrame(1,"Sleep End"); drawStepper(1,s_endH); }
  else if (hitStepperPlus(1, tx, ty)) { s_endH = (s_endH + 1) % 24; drawRowFrame(1,"Sleep End"); drawStepper(1,s_endH); }
  // Row 2 toggle
  else if (hitTogglePill(2, tx, ty)) { s_enabled = !s_enabled; drawRowFrame(2,"Enabled"); drawToggle(2, s_enabled); }

  return DsResult::NONE;
}
