#pragma once

enum class SettingsResult {
  NONE,
  WIFI_REQUESTED,
  LOCATION_REQUESTED,
  DISPLAY_REQUESTED,
  CLOSED,
};

void           settingsOpen();
SettingsResult settingsPoll();
