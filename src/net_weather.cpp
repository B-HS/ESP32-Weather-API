#include "net_weather.hpp"
#include "secrets.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

namespace {
  // Percent-encode an arbitrary UTF-8 string so Korean keywords pass through
  // an HTTP path safely.
  String urlEncode(const String& s) {
    String out;
    out.reserve(s.length() * 3);
    for (size_t i = 0; i < s.length(); i++) {
      uint8_t c = (uint8_t)s.charAt(i);
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
        out += (char)c;
      } else {
        char buf[4];
        snprintf(buf, sizeof(buf), "%%%02X", c);
        out += buf;
      }
    }
    return out;
  }

  // Fetch + parse JSON. We buffer the whole body into `body` then deserialize
  // because the chunked HTTPS stream isn't reliably consumable by ArduinoJson's
  // streaming parser (observed InvalidInput). `body` is scoped so it's freed
  // immediately after parse — no persistent heap footprint.
  bool httpsGetJson(const String& url, JsonDocument& doc, const JsonDocument* filter = nullptr) {
    WiFiClientSecure client;
    client.setInsecure();                 // TODO: pin CA once we're past dev
    client.setTimeout(10);                // seconds
    HTTPClient https;
    https.setTimeout(10000);
    if (!https.begin(client, url)) {
      Serial.println("[weather] https.begin failed");
      return false;
    }
    https.addHeader("X-Weather-Key", WEATHER_API_KEY);
    int code = https.GET();
    if (code != 200) {
      Serial.printf("[weather] HTTP %d for %s\n", code, url.c_str());
      https.end();
      return false;
    }
    {
      String body = https.getString();
      https.end();
      DeserializationError err = filter
          ? deserializeJson(doc, body, DeserializationOption::Filter(*filter))
          : deserializeJson(doc, body);
      if (err) {
        Serial.printf("[weather] JSON: %s\n", err.c_str());
        return false;
      }
    }   // body goes out of scope → released before we return
    return true;
  }
}

bool weatherFetchCurrent(int nx, int ny, WeatherNow* out) {
  String url = String(WEATHER_API_URL) + "/weather/current?nx=" + nx + "&ny=" + ny;
  JsonDocument doc;
  if (!httpsGetJson(url, doc)) return false;
  if (!(doc["success"].as<bool>())) {
    Serial.println("[weather] success=false");
    return false;
  }
  JsonVariant d = doc["data"];
  out->temperature        = d["temperature"]        | 0.0f;
  out->humidity           = d["humidity"]           | 0.0f;
  out->rainfall           = d["rainfall"]           | 0.0f;
  out->windDirection      = d["windDirection"]      | 0;
  out->windSpeed          = d["windSpeed"]          | 0.0f;
  out->baseDate           = String((const char*)(d["baseDate"]           | ""));
  out->baseTime           = String((const char*)(d["baseTime"]           | ""));
  out->ptyText            = String((const char*)(d["ptyText"]            | ""));
  out->windDirectionText  = String((const char*)(d["windDirectionText"]  | ""));
  return true;
}

bool weatherFetchShortForecast(int nx, int ny,
                               WeatherHourly* outArr, int maxN, int* outN) {
  *outN = 0;

  String url = String(WEATHER_API_URL) + "/weather/short-term?nx=" + nx + "&ny=" + ny;

  // Only parse the fields we need — response is ~60KB otherwise.
  JsonDocument filter;
  filter["success"] = true;
  {
    JsonObject data = filter["data"].to<JsonObject>();
    JsonArray fcsts = data["forecasts"].to<JsonArray>();
    JsonObject item = fcsts.add<JsonObject>();
    item["fcstDate"]    = true;
    item["fcstTime"]    = true;
    item["temperature"] = true;
    item["humidity"]    = true;
    item["sky"]         = true;
    item["pty"]         = true;
    item["pop"]         = true;
  }

  JsonDocument doc;
  if (!httpsGetJson(url, doc, &filter)) return false;
  if (!(doc["success"].as<bool>())) return false;

  JsonArray fcsts = doc["data"]["forecasts"].as<JsonArray>();
  for (JsonObject f : fcsts) {
    if (*outN >= maxN) break;
    WeatherHourly& h = outArr[*outN];
    h.fcstDate    = String((const char*)(f["fcstDate"]    | ""));
    h.fcstTime    = String((const char*)(f["fcstTime"]    | ""));
    h.temperature = f["temperature"] | 0.0f;
    h.humidity    = f["humidity"]    | 0;
    h.sky         = f["sky"]         | 0;
    h.pty         = f["pty"]         | 0;
    h.pop         = f["pop"]         | 0;
    (*outN)++;
  }
  return true;
}

bool weatherSearchLocations(const String& keyword,
                            LocationMatch* outArr, int maxN, int* outN) {
  *outN = 0;
  if (keyword.length() == 0) return false;

  String url = String(WEATHER_API_URL) + "/weather/locations/" + urlEncode(keyword);
  JsonDocument doc;
  if (!httpsGetJson(url, doc)) return false;
  if (!(doc["success"].as<bool>())) return false;

  JsonArray arr = doc["data"].as<JsonArray>();
  for (JsonObject it : arr) {
    if (*outN >= maxN) break;
    LocationMatch& m = outArr[*outN];
    m.gridX  = it["gridX"] | 0;
    m.gridY  = it["gridY"] | 0;
    m.level1 = String((const char*)(it["level1"] | ""));
    m.level2 = String((const char*)(it["level2"] | ""));
    m.level3 = String((const char*)(it["level3"] | ""));
    (*outN)++;
  }
  return true;
}
