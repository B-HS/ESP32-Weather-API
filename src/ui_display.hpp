#pragma once
#include <TFT_eSPI.h>

extern TFT_eSPI tft;

// ESP32-2432S028R "Cheap Yellow Display" (CYD). 2.8" 240×320 ILI9341 variant.
// This board needs ILI9341_2_DRIVER (set in platformio.ini) to avoid color/
// width-height issues. With that driver, setRotation(1) gives clean landscape
// 320×240 natively. No MADCTL override needed.
static constexpr uint8_t DISPLAY_ROTATION = 1;

inline void displayInit() {
  tft.init();
  tft.setRotation(DISPLAY_ROTATION);
  tft.invertDisplay(1);   // CYD typically needs color inversion
  tft.fillScreen(TFT_BLACK);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);
}

inline void setBacklight(bool on) {
  digitalWrite(TFT_BL, on ? HIGH : LOW);
}
