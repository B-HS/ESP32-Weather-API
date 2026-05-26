#pragma once
#include <cstdint>
#include <U8g2_for_TFT_eSPI.h>

// Pure KMA-code → (glyph codepoint + Korean label). The font used to render
// the glyph is chosen by the CALLER (so each UI section can pick its own size
// from the Open Iconic 2x/4x/6x/8x variants).

struct WeatherGlyph {
  uint8_t     cp;           // 0xFF = render snowflake primitive (no font glyph)
  const char* label;        // short English condition label
};

constexpr uint8_t GLYPH_SNOWFLAKE = 0xFF;

// hour is 0..23. Used to pick sun vs moon for "clear".
WeatherGlyph glyphForSkyPty(int sky, int pty, int hour = 12);
uint8_t      glyphForWifi(int rssiDbm);
