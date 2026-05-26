#pragma once
#include <Arduino.h>

// Thin wrapper around Preferences for all persisted user data.
// Namespace layout in NVS:
//   "wifi"  — ssid (str), pass (str)
//   "loc"   — nx (int32), ny (int32), name (str) [later, Phase 8]

bool   hasWifiCred();
bool   loadWifiCred(String& ssid, String& pass);
void   saveWifiCred(const String& ssid, const String& pass);
void   clearWifiCred();

bool   hasLocation();
bool   loadLocation(int& nx, int& ny, String& name);
void   saveLocation(int nx, int ny, const String& name);
void   clearLocation();

struct DisplaySleep {
  bool    enabled;
  uint8_t startH;   // 0..23
  uint8_t endH;     // 0..23; if endH <= startH, window wraps past midnight
};

bool   hasDisplaySleep();
bool   loadDisplaySleep(DisplaySleep& out);
void   saveDisplaySleep(const DisplaySleep& s);
void   clearDisplaySleep();
