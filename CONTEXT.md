# ESP32 Weather Display — Session Context

Full summary of the current project state so a fresh session can pick up without re-discovering the details below.

---

## 1. Project goal

Standalone ESP32 weather display. On-device UI that shows:

- Current temperature (big) + current time (big)
- Condition icon (sun/cloud/rain/snow/etc.)
- Low/High + humidity + wind speed + wind direction (arrow) + rain
- 14-slot hourly forecast strip (2 rows × 7 columns)
- Status bar at top-left (WiFi icon + "Connected") and top-right (last-update timestamp)

Data source: **KMA (기상청) VilageFcstInfoService 2.0** via `/Users/gkn/b-hub` (Korean weather API proxy). Not yet wired — UI uses demo data.

---

## 2. Hardware

- Board: **ESP32-2432S028R "Cheap Yellow Display" (CYD)** — SHCHV branded. Confirmed via spec dump: ESP32 dual-core, 2.8-inch TFT, resistive touch (XPT2046), SD slot, 32 Mbit flash, WiFi, Bluetooth.
- MCU: **ESP32-D0WD-V3**, MAC `14:08:08:9f:74:7c`, 4 MB flash
- USB serial: `/dev/cu.usbserial-3120`
- Display controller: **ILI9341 variant** — TFT_eSPI driver to use is **`ILI9341_2_DRIVER`**, NOT `ILI9341_DRIVER`. The "_2_" variant is required for the CYD's register timing; using the plain driver produces color inversion and width/height swap. Also requires `tft.invertDisplay(1)`.
- TFT pins (HSPI — not the default VSPI): MISO=12, MOSI=13, SCLK=14, CS=15, DC=2, RST=-1 (tied to EN), BL=21, TOUCH_CS=33.
- **Touch (XPT2046) is on its OWN software-ish SPI**, NOT the TFT's HSPI: CLK=25, CS=33, MOSI=32, MISO=39, IRQ=36. This means TFT_eSPI's built-in `calibrateTouch()`/`getTouch()` do NOT work on CYD (they assume shared SPI) — use the `XPT2046_Touchscreen` library on a separate `SPIClass(VSPI)` instance instead.
- Backup of factory firmware: `/Users/gkn/esp32-weather/backup/original_firmware_4MB.bin` (full 4MB image). Can be restored with `esptool --port /dev/cu.usbserial-3120 --baud 460800 write-flash 0x0 backup/original_firmware_4MB.bin`.

---

## 3. Current display configuration (VERIFIED WORKING)

```
TFT_eSPI env:          esp32_ili9341 (default)
driver flag:           -DILI9341_2_DRIVER=1
setRotation:           1  (native landscape 320 × 240)
invertDisplay(1)       applied in displayInit()
canvas:                CANVAS_W = 320, CANVAS_H = 240
MADCTL override:       NONE — we don't touch MADCTL manually anymore
```

**Long painful lesson from this session**: we originally tried `ILI9341_DRIVER` plus MADCTL bit tricks (MV/MX/MY override on top of `setRotation(2)`) to force 320×240 landscape because the plain driver clipped the right 80 px. That rabbit hole consumed hours. The actual fix is the `ILI9341_2_DRIVER` variant — once set, `setRotation(1)` gives the correct 320×240 landscape natively with correct colors. **Do NOT reintroduce MADCTL overrides.**

---

## 4. Project layout

```
/Users/gkn/esp32-weather/
├── CONTEXT.md                    ← this file
├── platformio.ini                ← default env esp32_ili9341, ILI9341_2_DRIVER, pin flags
├── backup/original_firmware_4MB.bin
├── fonts/Nanum_Gothic/           ← TTF sources (not actively used; kept for future)
├── icons/*.svg                   ← Phosphor SVG sources (not used — we switched to u8g2)
├── data/fonts/NotoKR-16.vlw      ← leftover VLW files (not loaded; font path replaced by u8g2)
├── tools/gen_font.py             ← Python VLW generator (abandoned, see §5)
├── tools/gen_icons.py            ← Python SVG→RGB565 atlas (abandoned, see §5)
└── src/
    ├── main.cpp                  ← all layout constants + rendering
    ├── ui_display.hpp            ← displayInit() with ILI9341_2 + setRotation(1) + invertDisplay
    ├── ui_icons.hpp              ← glyphForSkyPty, glyphForWifi declarations
    └── ui_icons.cpp              ← KMA code → u8g2 glyph codepoint mapping
```

---

## 5. Font + icon pipeline (u8g2 for everything)

Decision: abandoned the VLW + SVG→RGB565 pipeline entirely. Using **only u8g2 built-in fonts** via the `U8g2_for_TFT_eSPI` bridge library. Reasons:

- My custom VLW generator produced invalid files (Korean glyphs rendered as boxes).
- `tft.pushImage` of generated RGB565 icons conflicted with MADCTL overrides (orientation garbage).
- u8g2 renders through `drawPixel`, which is rotation-safe.

Fonts used (all in `namespace Fonts` in `main.cpp`):

- `KR_16` = `u8g2_font_unifont_t_korean2` (only 16 px Korean available in u8g2; we currently have no Korean in the UI, but the alias stays).
- ASCII sizes: `ASCII_7 / 8 / 10 / 11 / 13 / 15 / 18 / 22 / 28`.
- Digit-only (for temperature/time): `DIGITS_16 / 18 / 22 / 26 / 28 / 32 / 38 / 46 / 50 / 62`.
- Weather icons: `WEATHER_16 / 32 / 48 / 64` (Open Iconic weather, sizes 2x/4x/6x/8x).
- Embedded icons (for WiFi/etc.): `EMBED_8 / 16 / 32 / 48`.

**Verified glyph codepoints** (from upstream BDF files on GitHub):

Open Iconic Weather (all sizes have **only these 6** glyphs):

| cp   | glyph  |
|------|--------|
| 0x40 | cloud  |
| 0x41 | cloudy |
| 0x42 | moon   |
| 0x43 | rain   |
| 0x44 | star   |
| 0x45 | sun    |

- There is **no snowflake** in this set. We draw our own snowflake with primitives via `drawSnowflake(cx, cy, radius, color)` — 6 radial arms with cross strokes. `glyphForSkyPty` returns `GLYPH_SNOWFLAKE = 0xFF` for snow and the renderers detect that and call `drawSnowflake` instead of `u8f.write`.
- Clear-sky selection is time-of-day aware: `glyphForSkyPty(sky, pty, hour)`. 6 ≤ hour < 18 → sun (0x45); otherwise moon (0x42).

Open Iconic Embedded (relevant):

| cp   | glyph         |
|------|---------------|
| 0x40 | battery-empty |
| 0x47 | warning       |
| 0x4A | bluetooth     |
| 0x50 | wifi          |

`glyphForWifi` returns 0x50 for connected, 0x47 for disconnected. (Earlier mistakes used 0x40 and 0x47 which looked like battery and bluetooth — don't revert.)

---

## 6. Final UI layout (320 × 240 landscape)

Constants are all in `src/main.cpp` under `namespace Card / Hourly / StatusBar / Boundary`.

```
y  0..14   Status bar
           LEFT:  wifi icon (EMBED_8, 8 px) + "Connected" (ASCII_8, green/lightgrey)
           RIGHT: "Last update 04/23 12:34:56 (Thu)" (ASCII_8, darkgrey), right-aligned
y 14..84   Big card:
             ICON_X=10  (WEATHER_32, 32 px, yellow), baseline y=68
             TEMP_X=44  (DIGITS_50), baseline y=72, text "12.9"
             DEG_X=130  (DIGITS_22), baseline y=44, "°"
             TIME_X=170 (DIGITS_50), baseline y=72, cyan, text "12:34"
y 86..94   Info line (ASCII_8, centered via getUTF8Width sum):
             "Low 9 / High 23   Humidity 54%   Wind 1.3   Dir [arrow]WNW   Rain 0mm"
             Labels in darkgrey, values in white. Wind arrow drawn via drawWindArrow().
y 96       Divider (full-width, TFT_WHITE, drawFastHLine)
y 100..232 Hourly strip — 2 rows × 7 cols = 14 cells
             ROW1_Y=108, ROW2_Y=170, COL_W=45, START_X=3
             Inside each cell (45 px wide, ~60 px tall):
               HOUR at +2, +9  (ASCII_8 text "07".."20")
               ICON at +14, +30 (WEATHER_16, or drawSnowflake if cp==0xFF)
               TEMP at +2, +46 (ASCII_10 number)
               POP  at +2, +56 (ASCII_8 "20%")
               (REH value goes on the same POP line via drawHourlyCell — "20%/70")
```

- Top-card group is visually left-aligned (icon at x=10, not centered) because the full group otherwise didn't fit inside 320 once time was added.
- Info line is dynamically centered using `u8f.getUTF8Width(...)` at runtime.
- Snow icon: `cloudy` (0x41) was tried as substitute but user rejected — must use the primitive `drawSnowflake()` helper.
- Hourly demo data covers 07–20 o'clock. For KMA integration, feed real hour/sky/pty/temp/pop/reh into the 14-slot arrays.

---

## 7. Date-across-midnight handling (TODO)

User specified: in the hourly strip, when an hour crosses midnight (e.g. 23 → 00), the date of the next day should be shown in that cell using format `oo/oo/oo` (e.g. YY/MM/DD).

Current code does NOT implement this yet — demo data stays within a single day. When wiring KMA hourly forecast (which does span days), add a check in `drawHourlyCell`: if the cell's hour is 0 (or the date changed relative to the previous slot), render the date string above or in place of the hour label.

---

## 8. Plan / phase status

From `/Users/gkn/.claude/plans/1-shimmering-ullman.md`:

- ✅ **Phase 1**: Confirm TFT driver. (Took hours, finally landed on ILI9341_2_DRIVER.)
- ✅ **Phase 2**: Fonts + icons. (Pivoted: u8g2 bundled fonts + primitive snowflake, no SPIFFS assets.)
- ✅ **UI mock**: Full layout iterated with user feedback; matches §6. Demo data only.
- ✅ **Phase 3**: Touch calibration (XPT2046). `src/ui_touch.hpp|cpp` — dedicated `SPIClass(VSPI)` on CLK=25/CS=33/MOSI=32/MISO=39/IRQ=36, `XPT2046_Touchscreen` lib, 4-corner interactive calibration with automatic X/Y swap detection, stored in NVS namespace `touch` and auto-loaded on boot. API: `touchInit()`, `touchCalibrateAndSave()`, `touchClearCalibration()`, `touchRead(&x,&y)`. Verified on-device: red-dot test hits finger position accurately in all rotations.
- ✅ **Phase 4**: Keyboard widget. `src/ui_keyboard.hpp|cpp` — 5 rows × 10 cols × 24 tall, KB_TOP=120. API: `keyboardOpen(prompt, maxLen, mode=ASCII)`, `keyboardPoll()` (returns `NONE`/`SUBMITTED`/`CANCELLED`), `keyboardBuffer()`. ASCII mode: digits/letters/shift→uppercase+symbols/backspace/OK/cancel verified. Hangul dubeolsik mode: full cho/jung/jong compose with compound jungs (ㅘㅙㅚㅝㅞㅟㅢ), compound jongs (ㄳㄵㄶㄺㄻㄼㄽㄾㄿㅀㅄ), lazy-jong split on trailing vowel, UTF-8-aware backspace — verified typing "안녕". Layout has merged-cell SPACE spanning cols 1-7 on row 4 + LANG toggle ("한"/"EN") at row 4 col 0. **Important font quirk**: `u8g2_font_unifont_t_korean2` covers Hangul Syllables (U+AC00..D7A3) but NOT Compatibility Jamo (U+3131..U+318E). Same problem in all other u8g2 Korean/Japanese/Chinese/extended fonts (verified by getUTF8Width probe). Fix: `drawJamoGlyph()` draws all 33 compat jamo used by the dubeolsik keyboard as TFT primitives in a 16×16 cell; both key labels and buffer content route through this renderer when codepoint is in the compat jamo range.
- ✅ **Phase 5**: WiFi setup. `src/net_wifi.hpp|cpp` (scan/connect/status), `src/data_prefs.hpp|cpp` (NVS namespace "wifi" with ssid+pass keys), `src/ui_wifi_setup.hpp|cpp` (state machine SCANNING→LIST→PASSWORD→CONNECTING→SUCCESS/FAILED). AP list: signal bars (4-level from RSSI), SSID via u8g2 Korean font, yellow padlock if encrypted, paginated 6-per-page with [<] [Page] [>] [Scan] nav bar + top-right X cancel. Password entry reuses ui_keyboard in ASCII mode. Verified on-device: DHCP-allocated IP, saves to NVS, auto-reconnect on subsequent boot not yet wired (Phase 9).
- ✅ **Phase 6**: Weather client via b-hub proxy. `src/net_weather.hpp|cpp` talks HTTPS to `https://api.gumyo.net/api/weather/{current,ultra-short,short-term}` with header `X-Weather-Key`. b-hub already parses KMA XML → clean JSON, so ESP32 only consumes `{temperature, humidity, rainfall, windDirection, windSpeed, ptyText, windDirectionText, ...}` for current and `{fcstDate, fcstTime, temperature, humidity, sky, pty, pop}` per hourly slot. Uses `WiFiClientSecure::setInsecure()` for dev (skip cert pinning — harden in later phase). `ArduinoJson` with a filter doc on short-term so we don't blow memory on the ~60KB response. Credentials live in `include/secrets.h` (WEATHER_API_URL + WEATHER_API_KEY) — sourced from project-root `.env`; repo is private so not gitignored. Verified on-device for Seoul (nx=60, ny=127): live temp/humidity/wind + 20 hourly slots.
- ✅ **Phase 7**: Weather screen wired to real data. `main.cpp` now boots into: WiFi auto-connect from NVS → NTP (configTime KST-9) → `fetchWeather()` → `renderStatusBar` / `renderCurrentCard` / `renderHourlyStrip`. Hourly start index is selected by comparing `fcstDate+fcstTime` against NTP clock; labels switch to `MM/DD` when a slot's `fcstTime == "0000"`. Today's low/high computed from short-term `fcstDate == today`. `drawHourlyCell` now center-aligns all cell content (hour label, temp with °, pop/reh line in `"20% 70%"` form, no slash, color distinguishes cyan pop vs grey reh). Loop tick redraws only the big HH:MM on minute flip. `WEATHER_HOURLY_MAX = 48` to accommodate 3-day forecast window. **Known b-hub issue found + fixed**: `service/domain/weather/kma-api.ts::getBaseDateTime()` computed `new Date().getHours()` in the server's timezone; on UTC hosts this sent UTC hours as `baseTime` to KMA which returns KST-time-of-that-value, giving ~9h-old data. Fix shifts `now` by +9h and uses only `getUTC*/setUTC*` + inline KST formatting — does NOT touch shared `formatDate`/`formatTime` or TTL helpers (those are used by other features).
- ✅ **Phase 8**: Location search. `src/ui_location_search.hpp|cpp` — state machine INPUT (keyboardOpen HANGUL) → SEARCHING (synchronous HTTPS) → LIST (6/page paginated) → saves to NVS namespace `loc` (keys `nx`/`ny`/`name`) → CLOSED. `net_weather::weatherSearchLocations()` hits `GET /api/weather/locations/:keyword` with percent-encoded UTF-8 path; `data_prefs::{hasLocation,loadLocation,saveLocation,clearLocation}`. `main.cpp` loads NVS location at boot (`g_nx`/`g_ny`/`g_locName`), falls back to Seoul (60,127) when absent. Verified on-device: Korean keyword "금천구" → selected "서울특별시 금천구 가산동" → saved (nx=58, ny=125), subsequent boot shows 22.9°C for that grid.
- ✅ **Phase 9**: App state machine + auto-refresh. `main.cpp` has `enum class AppState { BOOT, WIFI_SETUP, LOCATION_SEARCH, WEATHER, SETTINGS }`. Boot decision tree: no WiFi creds → WIFI_SETUP, creds but can't connect → WIFI_SETUP, connected but no location → LOCATION_SEARCH, both → WEATHER. All individual dev MODE flags removed. Weather state runs `weatherTick()` each loop: 1s clock tick that only redraws the big HH:MM when the minute actually flips, and `WEATHER_REFRESH_MS = 10 min` auto-refetch+rerender. After any sub-screen closes, `advanceAfterSubscreen()` decides where to go.
- ✅ **Phase 10**: Settings hub. `src/ui_settings.hpp|cpp` — tap anywhere on the weather screen (below status bar, y > 16) opens a Settings page showing two rows: `WIFI` with current SSID + `Change` button, and `LOCATION` with saved location name + `Change` button. Top-right X closes back to weather. Tap row/button → WIFI_REQUESTED or LOCATION_REQUESTED → routes into the existing WIFI_SETUP / LOCATION_SEARCH screens. Sub-screen completion returns to WEATHER via `advanceAfterSubscreen()` which triggers a fresh fetch+render. Edge-suppression guard (`g_weatherPrevDown = true` on enter) prevents a still-held finger from re-opening settings immediately on weather re-entry.
- ✅ **Phase 11**: WiFi disconnect watchdog + 15-min reconnect. `weatherTick()` observes `WiFi.status()` each tick; on link-state change it updates `g_wifiConnected` and redraws the status bar. While disconnected, it tries `connectWifiFromNvs()` immediately once (first detection) then every 15 min (`WIFI_RECONNECT_INTERVAL_MS`). On reconnect success, triggers an immediate `fetchWeatherAndRender()`. The 10-min weather auto-refresh is now guarded to only fire while connected. Rationale: AP outages, travel, or power cycles can take the network away — the device needs to recover on its own without a user reboot.
- ✅ **Offline indicator + display sleep schedule**:
  - `g_fetchOk` tracked in `fetchWeatherAndRender()`. Status bar label now reads `"Connected"` (grey) when healthy, `"Connected  stale"` (yellow) when the link is up but the last fetch failed, or `"No WiFi"` (red) when disconnected.
  - Display sleep: new `data_prefs::DisplaySleep { enabled, startH, endH }` in NVS namespace `display`. `ui_display::setBacklight(bool)` drives TFT_BL (GPIO 21).
  - `ui_display_settings.hpp|cpp` — schedule editor with `HH:00` steppers (+/- wrap 0-23) + ON/OFF toggle + Save/Cancel.
  - `ui_settings.cpp` — third "DISPLAY" row shows current schedule (`"Always on"` when disabled or `"Sleep HH:00 - HH:00"` when enabled); tap routes to `SettingsResult::DISPLAY_REQUESTED`.
  - `main.cpp` — `AppState::DISPLAY_SETTINGS`. In WEATHER state, `applyBacklightForNow()` each tick computes `asleep = isInSleepWindow(hour)` (wrap-aware) and toggles backlight. Wrap-around windows like 22-6 are supported. A tap while backlight is off only wakes the screen for `WAKE_DURATION_MS = 30s` and is swallowed (does not also open Settings). A tap while awake extends the wake timer and can still open Settings.
- ✅ **Final render + efficiency pass**:
  - `enterWeather(bool doFetch = true)` — `SettingsResult::CLOSED` now calls `enterWeather(false)` so closing the settings hub without touching anything **re-renders from cache instead of doing a full HTTPS round-trip**. Preserves the 10-min auto-refresh cadence and avoids unnecessary TLS handshakes.
  - `fetchWeather()` is now all-or-nothing: stages into a local `WeatherNow tmpNow` + `static WeatherHourly tmpHourly[]` and only commits to `g_now`/`g_hourly` if both requests succeed. Keeps the hourly strip valid if only one leg of the fetch fails.
  - Keyboard key labels: ASCII-only labels render with `u8g2_font_profont15_tr` (crisper + less heap than unifont). `"한"` mode-switch and other non-ASCII labels stay on `unifont_t_korean2`. Compat jamo labels already go through the DIY `drawJamoGlyph()`.
  - Big-time right-edge: `renderBigTime()` clear width stops 1 px short of the boundary stroke, and `RIGHT_MARGIN = 15` pulls the clock slightly left so wider digits ("9" etc) don't push into the border.
- ✅ **Hardening pass** (post-Phase 11 cleanup):
  - **Heap monitor**: `weatherTick` prints `[heap] free/min/largestBlock` every 60s. Measured steady-state: free≈235KB, transient min≈144KB during fetch (body String + JsonDocument + TLS), largest block stays ≥110KB → no fragmentation.
  - **JSON parse path**: `https.getStream()` variant caused `InvalidInput` on b-hub's chunked responses. Reverted to `getString()` buffered in a scoped block so the body `String` is released immediately after `deserializeJson`.
  - **Canvas boundary fix**: `renderWeatherFull()` now calls `SHOW_CANVAS_BOUNDARY ? drawRect` as the LAST step — earlier, section `fillRect()`s inside each renderer were overwriting the 1px border.
  - **Daily scheduled reboot**: clock-tick inside `weatherTick` fires `ESP.restart()` at 00:00 and 12:00 KST (deduplicated via `mday*100+hour` key) as a safety net against any slow leak or creeping state we can't catch via the heap log alone.
  - **Touch release guard**: `ui_touch::touchWaitRelease()` (blocks while finger is down, + debounce). Called at the top of `settingsOpen / wifiSetupOpen / locationSearchOpen / keyboardOpen`, so a finger still pressing down from the previous screen's tap can't immediately trigger an action on whatever element happens to be underneath it in the newly-drawn screen.

Task list stored via TaskCreate IDs #6–#12 (see tasks tool).

---

## 9. Key architectural decisions carried forward

- **No LVGL, no widget framework.** Plain C++ with `namespace` constants and direct TFT_eSPI + u8g2 calls.
- **No MADCTL overrides.** `setRotation(1)` + `invertDisplay(1)` + `ILI9341_2_DRIVER` is enough. Any future orientation change should use `setRotation()` values 0..3 only.
- **No VLW fonts.** Everything through u8g2.
- **English labels only.** Korean 라벨 실험했다가 u8g2 한글 폰트 16 px 한 종류밖에 없어서 영문으로 통일. Location name is the only possible Korean in the UI (not currently shown).
- **Data source = KMA direct (HTTP).** b-hub is used only for `/location/{keyword}` search proxy (see plan file).

---

## 10. Commands cheatsheet

```bash
# Build + upload firmware
cd /Users/gkn/esp32-weather && pio run -e esp32_ili9341 -t upload

# Monitor serial (pio device monitor works in interactive terminals; in
# this harness use python3 pyserial snippet instead)

# Regenerate compile_commands.json for IDE
pio run -e esp32_ili9341 -t compiledb

# Restore factory firmware
esptool --port /dev/cu.usbserial-3120 --baud 460800 write-flash 0x0 backup/original_firmware_4MB.bin

# Full memory wipe
esptool --port /dev/cu.usbserial-3120 erase-flash
```

---

## 11. Pitfalls to NOT repeat next session

1. Do not flip MADCTL bits manually — `ILI9341_2_DRIVER` handles everything.
2. Do not use `ILI9341_DRIVER` (plain). Colors invert, dims swap.
3. Open Iconic weather font has only 6 glyphs — don't assume snowflake/umbrella/wind/etc. Verify codepoint from the BDF in the u8g2 repo before using.
4. `u8f.setCursor(x, y)` — `y` is the **baseline**, not the top. ASCII_N height ≈ N px, so y must be ≥ N for text to be on-screen.
5. u8g2 has only ONE Korean font (16 px unifont). No 14/12/10 Korean available. Use English labels where smaller text is needed.
6. The CYD panel's "Cheap Yellow Display" moniker is the single best search term for community resources when stuck on a hardware quirk.
7. **Do not use TFT_eSPI's built-in touch on CYD.** Its `calibrateTouch()`/`getTouch()` silently no-op because the XPT2046 is on a separate SPI bus from the TFT. Use `XPT2046_Touchscreen` on `SPIClass(VSPI)` with CLK=25/CS=33/MOSI=32/MISO=39/IRQ=36.
8. **u8g2's Korean fonts do NOT include Compatibility Jamo (ㄱ ㄴ ㅂ ㅏ ㅓ …).** Only precomposed Hangul Syllables (U+AC00..D7A3) render. For jamo labels on a keyboard we draw the glyphs ourselves in `ui_keyboard.cpp::drawJamoGlyph()`. If you add new jamo keys (e.g. to extend for compound vowels on a jamo-only keyboard), add their case to that switch.
9. **Beware merging-cell heuristics that compare struct fields.** Earlier the keyboard merged A_JAMO cells because all A_JAMO keys shared `ch=0`. Fix: only `A_NONE` acts as a span-continuation marker; any non-A_NONE cell is its own span start.
