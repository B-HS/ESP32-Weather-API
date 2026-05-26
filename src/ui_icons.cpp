#include "ui_icons.hpp"

WeatherGlyph glyphForSkyPty(int sky, int pty, int hour) {
  // Open Iconic weather BDF: 0x40 cloud, 0x41 cloudy, 0x42 moon, 0x43 rain,
  // 0x44 star, 0x45 sun. No snowflake — we draw that ourselves (GLYPH_SNOWFLAKE).
  const bool isNight = (hour < 6 || hour >= 18);

  if (pty == 1 || pty == 5) return { 0x43, "Rain" };
  if (pty == 3 || pty == 7) return { GLYPH_SNOWFLAKE, "Snow" };
  if (pty == 2 || pty == 6) return { 0x43, "Sleet" };

  switch (sky) {
    case 1:  return { isNight ? (uint8_t)0x42 : (uint8_t)0x45, isNight ? "Clear" : "Clear" };
    case 3:  return { 0x41, "Cloudy" };
    case 4:  return { 0x40, "Overcast" };
    default: return { isNight ? (uint8_t)0x42 : (uint8_t)0x45, "Clear" };
  }
}

uint8_t glyphForWifi(int rssiDbm) {
  // Open Iconic "embedded" set codepoints (verified against upstream BDF):
  //   0x40 battery-empty, 0x41 bell, 0x42 cog, 0x43 flash, 0x44 home,
  //   0x45 pencil, 0x46 pulse, 0x47 warning, 0x48 wrench, 0x49 battery-full,
  //   0x4A bluetooth, 0x4B contrast, 0x4C hard-drive, 0x4D lightbulb,
  //   0x4E power, 0x4F reload, 0x50 wifi.
  if (rssiDbm >= 0) return 0x47;   // warning icon when disconnected
  return 0x50;                      // wifi icon when connected
}
