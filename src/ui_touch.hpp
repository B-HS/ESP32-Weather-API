#pragma once
#include <TFT_eSPI.h>

extern TFT_eSPI tft;

// XPT2046 resistive touch on CYD. The touch controller is on its OWN SPI bus
// (not HSPI shared with the TFT) — CLK=25, CS=33, MOSI=32, MISO=39, IRQ=36.
// TFT_eSPI's built-in calibrateTouch/getTouch won't work because it assumes
// the touch shares the panel's HSPI.
//
// We run XPT2046_Touchscreen on a dedicated VSPI bus, then apply our own
// 4-corner affine calibration (stored in NVS "touch" namespace) to map raw
// ADC counts into screen coordinates in the current rotation.

bool touchInit();                // loads saved calibration; returns true if applied
void touchCalibrateAndSave();    // interactive 4-corner calibration, persists to NVS
void touchClearCalibration();    // wipes stored calibration
bool touchRead(uint16_t* x, uint16_t* y);  // true when a finger is down

// Block until the finger is lifted, plus a short debounce. Call at the top of
// any screen-open function so a still-held finger from the previous screen
// doesn't immediately trigger an action on the new one.
void touchWaitRelease(uint32_t debounceMs = 60, uint32_t maxWaitMs = 3000);
