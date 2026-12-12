# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

Arduino sketch for an ESP8266 (NodeMCU v2) driving a 4-module MAX72xx LED matrix. It cycles through time, weather, currency/crypto rates, DHT22 readings and calendar events. Single-threaded, no RTOS, no test suite — verification is compile + flash to hardware.

## Build / upload

There is no Makefile or PlatformIO config. The build output directory (`build/esp8266.esp8266.nodemcuv2/`) fixes the FQBN as `esp8266:esp8266:nodemcuv2`. Installed ESP8266 core is 3.1.2. **The device runs at 160 MHz** (`xtal=160`) — the CPU frequency is a board menu option, not stored in the repo, so pass it explicitly when building from a shell. Libraries resolve from `c:\Arduino\libraries\libraries` (the IDE sketchbook is `c:\Arduino\libraries`).

The Arduino IDE 2.x installed here bundles `arduino-cli`, which is the only way to build from a shell:

```bash
CLI="$LOCALAPPDATA/Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"
LIBS="c:/Arduino/libraries/libraries"

# Compile only (fastest way to check a change)
"$CLI" compile --fqbn esp8266:esp8266:nodemcuv2:xtal=160 --libraries "$LIBS" .

# Compile + upload over serial
"$CLI" upload --fqbn esp8266:esp8266:nodemcuv2:xtal=160 -p COM3 .

# Serial monitor (Logger writes at 115200)
"$CLI" monitor -p COM3 -c baudrate=115200
```

`arduino-cli lib list` shows what is installed; required third-party libraries are listed in README.md.

### Decoding a crash

Serial is 115200 (`Logger`), but the ROM bootloader prints its reset banner at 74880 — at 115200 that banner is garbage, and at 74880 the application log is garbage. Pick the baud for the half you need. `main_process.cpp` logs `ESP.getResetReason()` at boot, but only if the level is above `LOG_LEVEL_NONE`.

The reset banner names the fault before any stack decoding: `Soft WDT reset` / `Exception (4)` is a >3.2 s stall with no yield; `rst cause:4` + `wdt reset` is the ~8 s hardware watchdog; `Unhandled C++ exception: OOM` is a failed allocation; `Exception (28)` with `excvaddr=0x00000000` is a null dereference.

Decode addresses against the `.elf` that produced the running firmware — it is invalidated by any rebuild, so capture the dump before reflashing:

```bash
A2L="$LOCALAPPDATA/Arduino15/packages/esp8266/tools/xtensa-lx106-elf-gcc/3.1.0-gcc10.3-e5f9fec/bin/xtensa-lx106-elf-addr2line.exe"
"$A2L" -pfiaC -e build/esp8266.esp8266.nodemcuv2/HomeWatchWifi.ino.elf 0x4020d988 0x40212d2d
```

The `esp-exception-decoder` plugin is installed in the IDE and does this inline in the serial monitor.

**A clean checkout will not compile.** Two source files are gitignored because they hold real data and must be created locally:
- `Secret.cpp` — API keys, MQTT credentials, and the `deviceConfigs[]` MAC→config table. `Secret.h` is the published template; README.md has a complete working example.
- `BIRTHDAYS.cpp` — defines `calendarEvents[]` / `calendarEventsCount` declared in `birthdays.h`.

## Architecture

### Entry point indirection

`HomeWatchWifi.ino` contains a single `#include "main_process.h"`. The real `setup()` and `loop()` live in `main_process.cpp`. Never put logic in the `.ino`.

### Two-tier timing

There is no scheduler. Two independent clocks drive everything:

- **Fast tier** — `loop()` runs continuously, pumping `M.displayAnimate()` (MD_Parola scroll state machine) and advancing `Clock::loop()`. Display items change every `Timing::CLOCK_INTERVAL_SEC` (6 s), tracked with `millis()` deltas, not timers.
- **Slow tier** — a `Ticker` fires `runAllUpdates()` every `Timing::DATA_UPDATE_INTERVAL_SEC` (1200 s). That callback only sets `volatile bool isRunWeather`; all actual network I/O happens later in `fetchWeatherAndCurrency()` on the main loop. Do not add work to the callback (Ticker runs it in the SDK's task context, between `loop()` calls, so it must not block).

`fetchWeatherAndCurrency()` performs a full serialized update pass (OTA check → location, hourly → MQTT connect/publish/disconnect → timezone → weather → currency → calendar → brightness) and takes many seconds. It calls `init_clock_process()` when done, which resets the display sequence back to index 0.

### Display sequence

`Clock` (singleton, `clock.cpp`) holds `displaySequence[]`, an array of pointer-to-member-functions built once in `buildDisplaySequence()`. The sequence interleaves `displayTime` between every data item, and DHT22 entries are appended only when `IS_DHT_CONNECTED`.

To add a display item: write a `displayXxx()` wrapper method, declare it in `clock.h`, append it to `buildDisplaySequence()`, and check that `Display::MAX_DISPLAY_SEQUENCE` in `constants.h` still bounds the total (there is no bounds check on the writes).

Two collaborating behaviours worth knowing:
- `checkMinuteChange()` runs on every `loop()` iteration and, when the minute rolls over while a non-time item is showing, jumps to the nearest `displayTime` slot so the clock never looks stale.
- A display method with no data (`dataUSDValue == 0`, etc.) calls `Clock::skipCurrentDisplay()` rather than drawing a blank. That sets `lastChangeTime = 0` (never `millis() - interval`, which underflows near boot) and advances the index past the paired `displayTime`.

### Per-device configuration

The same firmware image runs on several physical devices. `initPerDevice()` (`global_config.cpp`) reads `WiFi.macAddress()` and looks it up in the flat `deviceConfigs[]` array from `Secret.cpp` via `findDeviceConfig()`. Unknown MACs fall back to English/`ESP_Unknown` defaults and log a warning. Config controls language, hostname, DHT presence, LED intensity, OTA, and MQTT.

The same MAC/hostname is also what OTA and the calendar key off: `pathOta` embeds MAC/hostname/IP/version, and calendar events with a non-empty `hostname` field target one board specifically.

### Global state, half-migrated

`global_config.cpp` defines plain globals (`lang_weather`, `sunrise`, `isMQTT`, …) declared `extern` in `global_config.h`. `DeviceState` (`device_state.h`) is a singleton of inline getters/setters wrapping those same globals. Both styles are in active use — `main_process.cpp` prefers `DeviceState`, most managers read the globals directly. Follow whichever the surrounding file uses; the underlying storage is identical.

### TLS

Every HTTPS call constructs its own short-lived `BearSSL::X509List` + `BearSSL::WiFiClientSecure` on the stack, with a pinned root CA. Three rules that the code comments already flag and that must be preserved:

1. **Declare `rootCA` before `client`** — destruction is reverse order, so the client must not outlive its trust anchors.
2. **Call `setClock()` first** — BearSSL validates certificate `notBefore`/`notAfter`, so the system clock must be set. It's a no-op once NTP has synced.
3. **Pin the root, not the leaf.** Roots are chosen to survive normal leaf/intermediate rotation.
4. **Always `setBufferSizes(Buffer::TLS_RX_SIZE, Buffer::TLS_TX_SIZE)`.** The BearSSL default is a 16 KB receive buffer; `_connectSSL()` takes that plus a ~3.4 KB `br_x509_minimal_context` plus the parsed trust anchor, ~21 KB in one allocation burst against a heap that has maybe 25–30 KB free and fragments across the cycle. Leaving the default throws `Unhandled C++ exception: OOM` from `operator new`. Too small fails gracefully (`connect()` returns false, retried); too large crashes.

   `getLocationAPI()` (`location_manager.cpp`) uses `Buffer::TLS_RX_SIZE_GEOLOCATION` (6 KB) instead: www.googleapis.com sends its certificate chain as one ~4.2 KB record, too close to the 4 KB size. It runs at most once per boot.

   **`ota_update.cpp` is a deliberate, field-tested exception** — it uses the 16 KB default buffer and `setInsecure()`. TLS for the OTA host is terminated by Zoraxy (a Go reverse proxy in front of nginx, which only sees plain HTTP). Go's `crypto/tls` ignores `max_fragment_length` and ramps record size up to 16 KB, so any smaller receive buffer stalls the ~600 KB download forever ("Stream Read Timeout" while TCP/WiFi stay healthy; 4 KB and 6 KB were both field-tested and failed). With a 16 KB buffer there is no heap room for the ~3.4 KB x509 validator, hence `setInsecure()`. Authenticity comes from **signed firmware** instead (`public.key`/`private.key` in the sketch folder, both gitignored; see "OTA signing" below). Do not "fix" this back to match the other clients, and don't try nginx `ssl_buffer_size` — nginx isn't doing the TLS.
5. **Cache a `BearSSL::Session` when the same host is hit repeatedly.** The handshake's RSA math (`br_i15_montymul`) is seconds of computation that never yields, even at 160 MHz. Resumption skips it entirely. `currency_manager.cpp` and `weather_manager.cpp` do this.

**Never disable the watchdog around a TLS call.** It is the obvious reflex when the handshake overruns the 3.2 s soft WDT, and it is wrong: `http.GET()` is connect + handshake + response wait, which can exceed the ~6 s the core allows the soft WDT to be stopped. The hardware watchdog then fires at ~8 s instead, with no exception dump — trading a diagnosable reset for an opaque one. Shorten the handshake instead (session resumption, 160 MHz).

`root_certs.h/.cpp` holds `ISRG_ROOT_X1` (Let's Encrypt), shared by the currency/crypto API and timezonedb. Host-specific roots live as file-local `PROGMEM` statics next to their use: USERTrust in `weather_manager.cpp` (OpenWeatherMap), GTS Root R4 in `location_manager.cpp` (ipify, and together with GTS Root R1 for the Google Geolocation API, which is called directly via `HTTPClient` rather than through the WifiLocation library). `ota_update.cpp` uses `setInsecure()` plus image signing instead of a pinned root (see point 4 above). Adding a new HTTPS endpoint means adding its root the same way, unless it has the same bulk-transfer tradeoffs OTA does.

### OTA signing

The ESP8266 core signs and verifies automatically when key files sit in the sketch folder: a prebuild hook turns `public.key` into `Updater_Signing.h` (`ARDUINO_SIGNING 1`), which makes the global `Update` verify an RSA-2048/SHA-256 signature on every OTA image, and the build signs its output with `private.key` via `openssl` on `PATH`. `ota_update.cpp` emits a `#warning` when building without `public.key`.

- **Deploy `HomeWatchWifi.ino.bin.signed`**, not `.bin` — the IDE's "Export compiled binary" exports the unsigned one. A signing-enabled device rejects an unsigned image. If the build log lacks `Signed binary:`, signing failed (e.g. `openssl` not on `PATH`) and no `.signed` file was written.
- `http/index.php` (gitignored, deployed by hand) compares the device's `x-ESP8266-sketch-md5` against the MD5 of the image **without** the trailing signature, because `ESP.getSketchMD5()` hashes only the image segments. Comparing against the whole signed file would re-send the update on every check.
- Signing keeps BearSSL's ~6 KB second stack (`stack_thunk`) allocated from boot, since the global `Update` holds a reference. TLS calls allocate it anyway, so peak heap is unchanged; idle free heap drops by ~6 KB.
- Losing `private.key` means no more OTA updates to signing-enabled devices — they need a USB flash with a new key.

### Time

There is one clock: `localEpoch()` (`time_manager.cpp`) = the SNTP-synced system clock `time(nullptr)` (UTC) + `offset` from timezonedb. `setClock()` starts SNTP once per boot via `configTime(0, 0, …)`, which also leaves `TZ` at UTC; SNTP then re-syncs itself hourly. Format local time with `gmtime_r()` on `localEpoch()`, never `localtime_r()`, or the offset is applied twice. `zoneEnd` is UTC, so it is compared with `time(nullptr)`. NTPClient and TimeLib were removed — they kept separate millis()-based clocks that could disagree.

### Logging

`Logger` singleton (`logger.h`) with `LOG_INFO`/`LOG_INFO_F` (flash string)/`LOG_INFO_FMT` (printf-style) macro families at five levels. See LOGGING.md. The macros check the level before evaluating their arguments, so expensive argument expressions cost nothing when that level is off.

**Gotcha:** `main_process.cpp` `setup()` currently sets `LOG_LEVEL_NONE`, so a stock build prints nothing on serial. Raise it to `LOG_LEVEL_DEBUG` when debugging, and consider whether to restore `NONE` before committing.

## ESP8266 constraints that shape the code

- ~4 KB stack. ArduinoJson is v7: use `JsonDocument` (heap-backed, grows as needed); `StaticJsonDocument`/`DynamicJsonDocument` are deprecated there and no longer put anything on the stack. Large API responses use a `DeserializationOption::Filter`.
- Heap **fragmentation** is what actually kills allocations, not total free — that's why `fetchWithRetry()` and the update cycle log `ESP.getMaxFreeBlockSize()` and `ESP.getHeapFragmentation()` alongside free heap.
- Prefer `snprintf()` into a fixed `char` buffer over `String` concatenation; `Buffer::` in `constants.h` holds the sizes. Use `F()` / `PROGMEM` for string literals. `const char*` over `String` in config structs.
- Watchdog: `loop()` ends with `ESP.wdtFeed()`; any loop that can run long must `yield()`. Blocking waits need an explicit `millis()` deadline — `waitForAnimation()`, `attemptDirectConnection()`, and `setClock()` all show the pattern.
- WiFi reconnect in `loop()` is deliberately non-blocking: auto-reconnect does the work, and `WiFi.reconnect()` is forced only after `Network::WIFI_FORCE_RECONNECT_MS` of downtime (it disconnects first, so calling it every check aborted the SDK's own attempt). Do not add a blocking reconnect loop there (the old `attemptReconnect()` blocked up to 10 s and was removed). `WiFi.persistent(false)` is set to avoid flash writes on every reconnect.
- Magic numbers belong in the namespaced constants in `constants.h` (`Timing`, `Retry`, `Display`, `Buffer`, `Sensor`, `Network`).

## Conventions

- Comments and log messages in English. Where a comment explains a past bug it is tagged `Bug fix #N:` and states the failure mode — preserve those when touching the surrounding code.
- 2-space indent (see CONTRIBUTING.md).
- File names are `snake_case.h/.cpp`, class names `PascalCase` (see CONTRIBUTING.md). `Secret.*` and `BIRTHDAYS.cpp` keep their names on purpose: they are matched by exact name in `.gitignore`, so a rename that misses it would stage real credentials. CHANGELOG.md and `code-analysis-progress.md` still use the pre-rename names (`MQTTClient`, `OTAUpdate`, `TimeManager`, `WiFiSetup`).
- `version_prg` in `global_config.cpp` is a `YYMMDD` string sent to the OTA server as `&ver=`; the server compares it to decide whether to serve an update. Bump it when producing a build meant to roll out over OTA.
- Cyrillic goes through `utf2rus()` (`led_display.cpp`), which remaps UTF-8 into the custom codepage of `CRMrusTxt` in `fonts.h`. Text drawn without it will render as garbage on the matrix.
- CHANGELOG.md describes `secure_client.h` and `error_handler.h/cpp`, which no longer exist — the SSL work described there was superseded by the pinned-root approach above. Treat CHANGELOG.md as historical.
