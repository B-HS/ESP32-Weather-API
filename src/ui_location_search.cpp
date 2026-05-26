#include "ui_location_search.hpp"
#include "ui_touch.hpp"
#include "ui_keyboard.hpp"
#include "net_weather.hpp"
#include "data_prefs.hpp"
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <U8g2_for_TFT_eSPI.h>

extern TFT_eSPI          tft;
extern U8g2_for_TFT_eSPI u8f;

namespace {
  constexpr int SCREEN_W     = 320;
  constexpr int SCREEN_H     = 240;
  constexpr int TITLE_H      = 20;
  constexpr int LIST_TOP     = 22;
  constexpr int ROW_H        = 28;
  constexpr int ROWS_PER_PG  = 6;
  constexpr int LIST_BOT     = LIST_TOP + ROW_H * ROWS_PER_PG;
  constexpr int NAV_Y        = 200;
  constexpr int NAV_H        = 40;

  constexpr uint16_t C_BG        = TFT_BLACK;
  constexpr uint16_t C_TITLE_FG  = TFT_WHITE;
  constexpr uint16_t C_ROW_BG    = 0x18E3;
  constexpr uint16_t C_ROW_BG2   = 0x1082;
  constexpr uint16_t C_ROW_HL    = 0x4208;
  constexpr uint16_t C_TEXT      = TFT_WHITE;
  constexpr uint16_t C_DIM       = 0x8410;
  constexpr uint16_t C_BTN       = 0x2945;
  constexpr uint16_t C_BTN_CANCEL= 0x6000;

  enum State : uint8_t {
    ST_INPUT,
    ST_SEARCHING,
    ST_LIST,
    ST_FAILED,
    ST_CLOSED,
  };

  State          s_state       = ST_INPUT;
  LsResult       s_result      = LsResult::NONE;
  int            s_page        = 0;
  LocationMatch  s_rows[LOCATION_SEARCH_MAX];
  int            s_rowsN       = 0;
  String         s_lastKeyword;
  uint32_t       s_stateEnter  = 0;
  bool           s_prevDown    = false;

  String composeName(const LocationMatch& m) {
    String s = m.level1;
    if (m.level2.length() > 0) s += " " + m.level2;
    if (m.level3.length() > 0) s += " " + m.level3;
    return s;
  }

  void drawTitleBar(const char* title) {
    tft.fillRect(0, 0, SCREEN_W, TITLE_H, C_ROW_BG);
    u8f.setFont(u8g2_font_profont15_tr);
    u8f.setForegroundColor(C_TITLE_FG);
    u8f.setBackgroundColor(C_ROW_BG);
    u8f.setCursor(8, 14);
    u8f.print(title);

    tft.fillRect(SCREEN_W - 24, 2, 22, 16, C_BTN_CANCEL);
    u8f.setBackgroundColor(C_BTN_CANCEL);
    u8f.setCursor(SCREEN_W - 17, 14);
    u8f.print("X");
  }

  bool hitCancelX(int tx, int ty) {
    return tx >= SCREEN_W - 24 && ty < TITLE_H;
  }

  void drawRow(int slot, const LocationMatch& m, bool highlight) {
    int y = LIST_TOP + slot * ROW_H;
    uint16_t bg = highlight ? C_ROW_HL : ((slot & 1) ? C_ROW_BG2 : C_ROW_BG);
    tft.fillRect(0, y, SCREEN_W, ROW_H - 1, bg);

    u8f.setFont(u8g2_font_unifont_t_korean2);
    u8f.setForegroundColor(C_TEXT);
    u8f.setBackgroundColor(bg);
    u8f.setCursor(8, y + 18);
    u8f.print(composeName(m));

    // grid on the right, small label
    char grid[24];
    snprintf(grid, sizeof(grid), "(%d,%d)", m.gridX, m.gridY);
    u8f.setFont(u8g2_font_5x8_tr);
    u8f.setForegroundColor(C_DIM);
    int gw = u8f.getUTF8Width(grid);
    u8f.setCursor(SCREEN_W - gw - 8, y + 22);
    u8f.print(grid);
  }

  void drawNavBar(int totalPages) {
    tft.fillRect(0, NAV_Y, SCREEN_W, NAV_H, C_ROW_BG);
    tft.drawFastHLine(0, NAV_Y, SCREEN_W, C_ROW_HL);
    const int BW = 80;
    char mid[16];
    snprintf(mid, sizeof(mid), "%d/%d", s_page + 1, totalPages);
    const char* lbls[4] = { "<", mid, ">", "New" };
    for (int i = 0; i < 4; i++) {
      int bx = i * BW;
      tft.fillRect(bx + 2, NAV_Y + 4, BW - 4, NAV_H - 8, C_BTN);
      u8f.setFont(u8g2_font_profont15_tr);
      u8f.setForegroundColor(C_TITLE_FG);
      u8f.setBackgroundColor(C_BTN);
      int lw = u8f.getUTF8Width(lbls[i]);
      u8f.setCursor(bx + (BW - lw) / 2, NAV_Y + NAV_H / 2 + 5);
      u8f.print(lbls[i]);
    }
  }

  void renderList() {
    tft.fillRect(0, TITLE_H, SCREEN_W, SCREEN_H - TITLE_H, C_BG);
    char title[64];
    snprintf(title, sizeof(title), "Results for \"%s\" (%d)",
             s_lastKeyword.c_str(), s_rowsN);
    drawTitleBar(title);

    int start = s_page * ROWS_PER_PG;
    for (int i = 0; i < ROWS_PER_PG; i++) {
      int idx = start + i;
      if (idx >= s_rowsN) {
        tft.fillRect(0, LIST_TOP + i * ROW_H, SCREEN_W, ROW_H - 1, C_BG);
      } else {
        drawRow(i, s_rows[idx], false);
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
  }

  void enter(State s) {
    s_state = s;
    s_stateEnter = millis();
  }

  void openKeyboard() {
    keyboardOpen("Search location (Korean)", 24, KbMode::HANGUL);
    enter(ST_INPUT);
  }

  void runSearch() {
    renderStatus("Location Search", "Searching...", TFT_CYAN);
    enter(ST_SEARCHING);
    int n = 0;
    if (!weatherSearchLocations(s_lastKeyword, s_rows, LOCATION_SEARCH_MAX, &n) || n == 0) {
      renderStatus("Location Search",
                   n == 0 ? "No results. Tap to retry." : "Search failed. Tap to retry.",
                   n == 0 ? TFT_YELLOW : TFT_RED);
      s_rowsN = 0;
      enter(ST_FAILED);
      return;
    }
    s_rowsN = n;
    s_page = 0;
    enter(ST_LIST);
    renderList();
  }
}

void locationSearchOpen() {
  touchWaitRelease();
  s_result = LsResult::NONE;
  s_page = 0;
  s_rowsN = 0;
  s_lastKeyword = "";
  s_prevDown = false;
  openKeyboard();
}

LsResult locationSearchPoll() {
  uint16_t tx, ty;
  bool down = touchRead(&tx, &ty);
  bool edge = down && !s_prevDown;
  s_prevDown = down;

  switch (s_state) {
    case ST_INPUT: {
      KbResult kr = keyboardPoll();
      if (kr == KbResult::SUBMITTED) {
        s_lastKeyword = String(keyboardBuffer());
        s_lastKeyword.trim();
        if (s_lastKeyword.length() == 0) {
          openKeyboard();
          return LsResult::NONE;
        }
        runSearch();
      } else if (kr == KbResult::CANCELLED) {
        s_result = LsResult::CANCELLED;
        enter(ST_CLOSED);
      }
      return LsResult::NONE;
    }

    case ST_SEARCHING:
      return LsResult::NONE;   // synchronous fetch inside runSearch

    case ST_LIST: {
      if (!edge) return LsResult::NONE;
      if (hitCancelX(tx, ty)) {
        s_result = LsResult::CANCELLED;
        enter(ST_CLOSED);
        return LsResult::NONE;
      }
      if (ty >= NAV_Y) {
        int totalPages = (s_rowsN + ROWS_PER_PG - 1) / ROWS_PER_PG;
        if (totalPages < 1) totalPages = 1;
        int btn = tx / 80;
        if (btn == 0 && s_page > 0)                 { s_page--; renderList(); }
        else if (btn == 2 && s_page < totalPages-1) { s_page++; renderList(); }
        else if (btn == 3)                          { openKeyboard(); }
        return LsResult::NONE;
      }
      if (ty >= LIST_TOP && ty < LIST_BOT) {
        int slot = (ty - LIST_TOP) / ROW_H;
        int idx = s_page * ROWS_PER_PG + slot;
        if (idx >= 0 && idx < s_rowsN) {
          drawRow(slot, s_rows[idx], true);
          delay(120);
          const LocationMatch& m = s_rows[idx];
          String name = composeName(m);
          saveLocation(m.gridX, m.gridY, name);
          Serial.printf("[loc] saved nx=%d ny=%d name=%s\n", m.gridX, m.gridY, name.c_str());
          renderStatus("Saved", "Returning...", TFT_GREEN);
          delay(700);
          s_result = LsResult::SAVED;
          enter(ST_CLOSED);
        }
      }
      return LsResult::NONE;
    }

    case ST_FAILED: {
      if (edge) {
        if (hitCancelX(tx, ty)) {
          s_result = LsResult::CANCELLED;
          enter(ST_CLOSED);
        } else {
          openKeyboard();
        }
      }
      return LsResult::NONE;
    }

    case ST_CLOSED:
      return s_result;
  }
  return LsResult::NONE;
}
