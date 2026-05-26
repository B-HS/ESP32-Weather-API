#include "net_wifi.hpp"

void wifiBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);    // erase any lingering config
  delay(50);
}

void wifiStartScan() {
  WiFi.scanDelete();
  WiFi.scanNetworks(/*async=*/true, /*hidden=*/false);
}

int wifiScanCount() { return WiFi.scanComplete(); }

ApInfo wifiScanResult(int idx) {
  ApInfo a;
  a.ssid    = WiFi.SSID(idx);
  a.rssi    = WiFi.RSSI(idx);
  a.encType = (uint8_t)WiFi.encryptionType(idx);
  a.channel = (uint8_t)WiFi.channel(idx);
  return a;
}

void wifiScanClear() { WiFi.scanDelete(); }

void wifiConnectBegin(const String& ssid, const String& pass) {
  if (pass.length() == 0) WiFi.begin(ssid.c_str());
  else                    WiFi.begin(ssid.c_str(), pass.c_str());
}

wl_status_t wifiStatus() { return WiFi.status(); }

void wifiDisconnect() { WiFi.disconnect(false, false); }

bool wifiIsOpenEnc(uint8_t encType) {
  return encType == WIFI_AUTH_OPEN;
}
