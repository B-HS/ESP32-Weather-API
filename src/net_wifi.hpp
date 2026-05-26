#pragma once
#include <Arduino.h>
#include <WiFi.h>

struct ApInfo {
  String  ssid;
  int32_t rssi;
  uint8_t encType;   // WIFI_AUTH_OPEN == open network
  uint8_t channel;
};

void        wifiBegin();                // STA mode, disconnect any prior session
void        wifiStartScan();            // async scan
int         wifiScanCount();            // -2 = still scanning, -1 = error, else count
ApInfo      wifiScanResult(int idx);
void        wifiScanClear();

void        wifiConnectBegin(const String& ssid, const String& pass);
wl_status_t wifiStatus();
void        wifiDisconnect();
bool        wifiIsOpenEnc(uint8_t encType);
