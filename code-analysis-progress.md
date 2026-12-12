# Code Analysis & Cleanup — Progress

_Last updated: 2026-10-24. Status: **Phase 5 (Cleanup) applied on branch `cleanup/dead-code` — compiles; uncommitted; awaiting hardware test.**_

## How to continue in a new chat

> "Continue code analysis — please read `code-analysis-progress.md` to understand where we left off, then proceed with the next phase."

### Workflow rules (carry over verbatim)
- Phases: 1 Discovery → 2 Scanning → 3 Analysis → 4 Review → 5 Cleanup.
- **Never delete or modify code without explicit approval** of the specific finding IDs below.
- Before any change: confirm the working tree is clean (`git status`) — git is the backup/rollback (`git restore <file>` / `git revert`). Work on a branch, not `main`.
- Apply changes incrementally, one group at a time, **compiling after each group** (command below). Hardware flash is the user's call.
- Update this file after every major step.

### Build check (from CLAUDE.md)
```bash
CLI="$LOCALAPPDATA/Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"
"$CLI" compile --fqbn esp8266:esp8266:nodemcuv2:xtal=160 --libraries "c:/Arduino/libraries/libraries" .
```
Baseline (2026-10-24, HEAD c24c870, signing enabled): RAM 40708 B (BSS 28104), IRAM 28343 B, flash 572484 B.
After cleanup (same config):                         RAM 40364 B (BSS 27784), IRAM 28311 B, flash 570036 B → **−344 B RAM, −32 B IRAM, −2448 B flash**.
(Note: a build without `public.key` has signing off and is ~4 KB smaller; compare like with like.)

## Project context
- ESP8266 (NodeMCU v2) Arduino sketch, C++ (Arduino core 3.1.2), ~3.8 k lines excluding `fonts.h`. See CLAUDE.md for architecture.
- No test suite; verification = compile + flash.
- Gitignored local files that must exist to build: `Secret.cpp`, `BIRTHDAYS.cpp`. They are part of the reference graph but were not printed (they hold credentials).
- Scope chosen: full codebase, conservative; unused includes, dead functions, unused variables/constants, commented-out code. Excluded: `fonts.h` (font data), `build/`, `http/`, library code.

## Completed phases
- [x] 1 Discovery — all 37 tracked source files read.
- [x] 2 Scanning — every candidate identifier grepped across all `.cpp/.h` (incl. Secret.cpp/BIRTHDAYS.cpp) and docs.
- [x] 3 Analysis — A1 measured with two scratch builds (baseline vs. include removed). Both compile.
- [x] 4 Review — user approved "do all changes".
- [x] 5 Cleanup — every A and B item applied (details below). Compile verified, signed binary produced.

### What was applied
- A1–A12 as listed.
- B1: **removed** `isWebClientNeeded` / `isReadWeather` (all 10 devices had readWeather=true, so no behaviour change). Edited `Secret.h`, README example, and this machine's local `Secret.cpp` (backup: scratchpad `Secret.cpp.bak`). **Any other machine's `Secret.cpp` must drop those two columns.**
- B2: `setDeviceConfig()` removed from `Secret.h` and local `Secret.cpp`.
- B3: `Clock::detach()` / `detachInterrupt_clock_process()` and call site removed; CLAUDE.md updated.
- B4: `readCrypto()` merged into `readCurrency()`.
- B5: `wifi_reset()` removed. B6: unused `DeviceState` accessors removed (kept getHostname, getWatchName, isOtaRequired, isMqttEnabled). B7: `Retry::` constants used directly. B8: `getLogLevel()` removed.
- `Bug fix #7` comments kept verbatim.

## Findings

### Group A — dead code, behaviour-neutral (recommended)

| ID | Location | Finding | Evidence |
|----|----------|---------|----------|
| A1 | `global_config.h:3` | `#include <ArduinoOTA.h>` is unused (OTA uses `ESPhttpUpdate`), but it links the ArduinoOTA library and mDNS responder, including their global `ArduinoOTA` / `MDNS` objects. Replace with `#include <ESP8266WiFi.h>` (needed for `WiFi.macAddress()`). | Linker map shows `ArduinoOTA` and `MDNS` in .bss. Scratch build: **−296 B RAM, −2080 B flash, −32 B IRAM**. Compiles. |
| A2 | `constants.h:51`, `clock.h:11` | `Display::DISPLAY_CYCLE_LENGTH` never used; stale comment in clock.h refers to it. | grep: definition only |
| A3 | `constants.h:97-100`, `dht22_manager.h:7` | `Sensor::DHT_PIN` / `Sensor::HUMIDITY_DELTA_DEFAULT` unused; the pin is actually the duplicate `#define DHTPIN 12`. **Proposed:** make `Dht22_manager` use `Sensor::DHT_PIN` and drop `#define DHTPIN` (per CLAUDE.md "magic numbers belong in constants.h"); delete `HUMIDITY_DELTA_DEFAULT`. README:35 mentions `DHTPIN` → update. | grep |
| A4 | `constants.h:104` | `Network::WIFI_RECONNECT_ATTEMPTS` unused (left over from the removed `attemptReconnect()`). | grep |
| A5 | `weather_manager.h:24`, `.cpp:62` | `WeatherManager::humidity` only zeroed in ctor; `main_ext_humidity` is the field actually used. | grep |
| A6 | `clock.h:59`, `clock.cpp:19` | `Clock::isTransitioning` written in `init()`, never read. | grep |
| A7 | `TimeManager.cpp:9,77,93`, `TimeManager.h:15` | `zoneStart` global written, never read (only `zoneEnd` is used). Remove var, extern, assignment and the `filter["zoneStart"]` entry. | grep |
| A8 | `global_config.cpp:96-99`, `.h:33` | `getNumberWithZerro()` never called. | grep |
| A9 | `WiFiSetup.cpp:190-208`, `.h:13,16` | `WIFISetup::isConnected()` and `getStatusString()` never called. | grep |
| A10 | commented-out code | `main_process.cpp:92` `// printCityToScreen();` (already called inside `ntp_init()`); `led_display.cpp:190,193` stale "MAX7201" comment + commented `displayText`; `main_process.h:20` `//extern WeatherManager weatherManager;`. | read |
| A11 | stale breadcrumbs | "moved to constants.h" comments: `clock.h:11`, `led_display.h:15`, `main_process.h:16`. | read |
| A12 | unused includes | `device_state.cpp` → `logger.h`; `clock.h` → `<Ticker.h>` (Clock has no Ticker; `main_process.h` includes it itself); `OTAUpdate.h` → `clock.h` (OTA needs only `printText`, from `led_display.h`). Each must be compile-verified. | read |

### Group B — needs a decision

| ID | Location | Finding | Recommendation |
|----|----------|---------|----------------|
| B1 | `global_config.*`, `Secret.h` `DeviceConfig`, `device_state.h` | **Config flags `isWebClientNeeded` and `isReadWeather` are read from the per-device table but never acted on.** A device configured with `isReadWeather=false` still fetches weather. | Your call: (a) wire `isReadWeather` into the update cycle (behaviour change), or (b) remove both fields; that needs edits to `Secret.h`, **every machine's `Secret.cpp`** (positional aggregate init), README example. Leave untouched until decided. |
| B2 | `Secret.h:54`, `Secret.cpp:51` | `setDeviceConfig()` is an empty function "kept for call-site compatibility", but there are no call sites. | Remove from `Secret.h` + README example; `Secret.cpp` is local — remove there by hand (an unused definition is harmless if left). |
| B3 | `clock.cpp:22-26,208`, `clock.h:18,75`, `main_process.cpp:106-107` | `Clock::detach()` / `detachInterrupt_clock_process()` are empty no-ops from the old timer design, still called each cycle. | Remove, plus call site, its "Clock process detached" log line, and the CLAUDE.md:63 mention. |
| B4 | `currency_manager.cpp:235-244` | `readCrypto()` is identical to `readCurrency()` except for a log string. | Merge into one; optional. |
| B5 | `WiFiSetup.cpp:177-188` | `WIFISetup::wifi_reset()` never called. Could be intentionally kept for a future reset button. | Keep unless you say otherwise. |
| B6 | `device_state.h` | 18 of 22 `DeviceState` accessors unused (all setters). Inline, zero binary cost; part of the documented half-migration. | Keep (no benefit, adds churn). |
| B7 | `TimeManager.cpp:15`, `location_manager.cpp:71` | `maxAttemptsTimes` / `maxAttemptsLoc` are mutable external-linkage globals copying `Retry::` constants (leftover of Bug fix #7). | Use `Retry::MAX_ATTEMPTS_*` directly; optional. |
| B8 | `logger.h:22` | `Logger::getLogLevel()` unused. | Keep: natural public API, trivial. |

### Checked and NOT dead (don't re-investigate)
`forceDisplayText`, `setIntensity`, `formatTime`, `printCityToScreen`, `getDayOfWeek`, `grad/getGradValue`, `newMessageAvailable`, `espClient`, `ntpUDP`, `pathOta`, `findDeviceConfig`, `DEVICE_CONFIG_COUNT`, `load/saveConfiguration`, `homeHumidity` (used locally only, trivial), all `Timing::`/`Retry::`/`Buffer::` constants.

## Next steps
1. User flashes one device over USB and checks boot, display cycle, weather/currency, MQTT (ESP_Parent / ESP_Dan).
2. Commit on `cleanup/dead-code`, merge. Bump `version_prg` if rolling out via OTA.
3. Update `Secret.cpp` on any other build machine (B1).

## ESP8266 review follow-up (2026-10-26, same branch, uncommitted)

User approved items 2–5 of the ESP8266 correctness scan; item 1 (move DHT22 off GPIO12/HSPI MISO to GPIO4) is **not** applied — needs rewiring.

- **2 printText():** no longer scrolls by hand (250 ms/char). Static, non-blocking, calls `M.displayText()` directly — `M.print()` went through `MD_Parola::write(buf,size)`, which animates a heap copy and frees it (dangling pointer). OTA texts now "OTA"/"Done" (fit 5 chars). WiFi SSID / "WIFI AP" / "WiFi FAIL" use `displayTextInSetup()`; the fixed `delay(2000)`/`delay(3000)` are gone.
- **3 ArduinoJson v7:** `DynamicJsonDocument`/`StaticJsonDocument` → `JsonDocument`; `Buffer::JSON_WEATHER_SIZE`/`JSON_LOCATION_SIZE` removed. `tm = {}`; date `snprintf` bounded. Zero project warnings with `--warnings all`.
- **4 One clock:** NTPClient and TimeLib removed. `localEpoch()` = `time(nullptr)` (SNTP, UTC) + `offset`. `ntp_init()` calls `setClock()`; update cycle no longer polls NTP (SNTP re-syncs hourly). Minute switch, display, calendar, brightness all read `localEpoch()`.
- **5:** `IRAM_ATTR` dropped from the Ticker callback.

Build after these (signed, xtal=160): RAM 40132 B, IRAM 28291 B, flash 568456 B (vs 40364 / 28311 / 570068 before). **Not yet flashed.**
