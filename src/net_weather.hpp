#pragma once
#include <Arduino.h>

// Thin wrapper over the b-hub weather proxy (https://api.gumyo.net/api/weather).
// Everything comes back as pre-parsed JSON — the ESP32 just has to speak HTTPS
// and drop the fields it cares about into these structs.

struct WeatherNow {
  float   temperature;     // °C
  float   humidity;        // %
  float   rainfall;        // mm in the last hour
  int     windDirection;   // 0..359
  float   windSpeed;       // m/s
  String  baseDate;        // "YYYYMMDD"
  String  baseTime;        // "HH00"
  String  ptyText;         // e.g. "없음", "비"
  String  windDirectionText;
};

struct WeatherHourly {
  String  fcstDate;
  String  fcstTime;        // "HH00"
  float   temperature;
  int     humidity;
  int     sky;
  int     pty;
  int     pop;             // precipitation probability, %
};

constexpr int WEATHER_HOURLY_MAX = 48;

struct LocationMatch {
  int     gridX;
  int     gridY;
  String  level1;
  String  level2;
  String  level3;
};

constexpr int LOCATION_SEARCH_MAX = 30;

bool weatherFetchCurrent(int nx, int ny, WeatherNow* out);
bool weatherFetchShortForecast(int nx, int ny,
                               WeatherHourly* outArr, int maxN, int* outN);
bool weatherSearchLocations(const String& keyword,
                            LocationMatch* outArr, int maxN, int* outN);
