#include "data_prefs.hpp"
#include <Preferences.h>

namespace {
  constexpr const char* NS_WIFI      = "wifi";
  constexpr const char* KEY_SSID     = "ssid";
  constexpr const char* KEY_PASS     = "pass";

  constexpr const char* NS_LOC       = "loc";
  constexpr const char* KEY_NX       = "nx";
  constexpr const char* KEY_NY       = "ny";
  constexpr const char* KEY_NAME     = "name";

  constexpr const char* NS_DISP      = "display";
  constexpr const char* KEY_EN       = "en";
  constexpr const char* KEY_START    = "start";
  constexpr const char* KEY_END      = "end";
}

bool hasWifiCred() {
  Preferences p;
  if (!p.begin(NS_WIFI, true)) return false;
  bool present = p.isKey(KEY_SSID);
  p.end();
  return present;
}

bool loadWifiCred(String& ssid, String& pass) {
  Preferences p;
  if (!p.begin(NS_WIFI, true)) return false;
  if (!p.isKey(KEY_SSID)) { p.end(); return false; }
  ssid = p.getString(KEY_SSID, "");
  pass = p.getString(KEY_PASS, "");
  p.end();
  return ssid.length() > 0;
}

void saveWifiCred(const String& ssid, const String& pass) {
  Preferences p;
  if (!p.begin(NS_WIFI, false)) return;
  p.putString(KEY_SSID, ssid);
  p.putString(KEY_PASS, pass);
  p.end();
}

void clearWifiCred() {
  Preferences p;
  if (!p.begin(NS_WIFI, false)) return;
  p.remove(KEY_SSID);
  p.remove(KEY_PASS);
  p.end();
}

bool hasLocation() {
  Preferences p;
  if (!p.begin(NS_LOC, true)) return false;
  bool present = p.isKey(KEY_NX) && p.isKey(KEY_NY);
  p.end();
  return present;
}

bool loadLocation(int& nx, int& ny, String& name) {
  Preferences p;
  if (!p.begin(NS_LOC, true)) return false;
  if (!p.isKey(KEY_NX)) { p.end(); return false; }
  nx   = p.getInt(KEY_NX, 0);
  ny   = p.getInt(KEY_NY, 0);
  name = p.getString(KEY_NAME, "");
  p.end();
  return nx > 0 && ny > 0;
}

void saveLocation(int nx, int ny, const String& name) {
  Preferences p;
  if (!p.begin(NS_LOC, false)) return;
  p.putInt(KEY_NX, nx);
  p.putInt(KEY_NY, ny);
  p.putString(KEY_NAME, name);
  p.end();
}

void clearLocation() {
  Preferences p;
  if (!p.begin(NS_LOC, false)) return;
  p.remove(KEY_NX);
  p.remove(KEY_NY);
  p.remove(KEY_NAME);
  p.end();
}

bool hasDisplaySleep() {
  Preferences p;
  if (!p.begin(NS_DISP, true)) return false;
  bool present = p.isKey(KEY_EN);
  p.end();
  return present;
}

bool loadDisplaySleep(DisplaySleep& out) {
  Preferences p;
  if (!p.begin(NS_DISP, true)) return false;
  if (!p.isKey(KEY_EN)) { p.end(); return false; }
  out.enabled = p.getBool(KEY_EN, false);
  out.startH  = (uint8_t)p.getUChar(KEY_START, 22);
  out.endH    = (uint8_t)p.getUChar(KEY_END,   6);
  p.end();
  return true;
}

void saveDisplaySleep(const DisplaySleep& s) {
  Preferences p;
  if (!p.begin(NS_DISP, false)) return;
  p.putBool(KEY_EN,    s.enabled);
  p.putUChar(KEY_START, s.startH);
  p.putUChar(KEY_END,   s.endH);
  p.end();
}

void clearDisplaySleep() {
  Preferences p;
  if (!p.begin(NS_DISP, false)) return;
  p.remove(KEY_EN);
  p.remove(KEY_START);
  p.remove(KEY_END);
  p.end();
}
