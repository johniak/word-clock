# Web interface for the word clock (ESP32 + Raspberry Pi)

Date: 2026-11-28
Status: approved. Steps 1–2 (API, Raspberry Pi, page) done in PR #19; step 3 (ESP32) built to the plan in `docs/superpowers/plans/2026-12-01-web-interface-esp32.md`, its checks on a real clock (the plan's "Done when" list) still to run; step 4 to do.

## Why

Today every setting is compiled in (ESP32 `config.h`) or passed on the command line (Pi `install.sh`). Changing Wi‑Fi, time zone or brightness means reflashing or SSH. A web page on the clock fixes that, and moving settings out of the firmware is also the prerequisite for OTA updates from GitHub releases (one binary for everyone, settings kept on the device).

The idea of a setup web page comes from bmellink's fork (issue #11). We do not merge the fork; we build our own, credit him in the README and on the page.

## Goals

- One web interface, identical on ESP32 and Raspberry Pi: same files, same JSON API.
- First setup over the clock's own access point when it has no working Wi‑Fi. If `config.h` already has Wi‑Fi credentials the access point is skipped.
- Settings: Wi‑Fi, time zone (by city), brightness.
- Status: live mirror of the face (same words and colours as the LEDs), Wi‑Fi, address, version, uptime.
- Tests: every LED in wiring order, every word, the hourly animation, and "back to the time".
- Vanilla HTML/CSS/JS, no build step, no CDN, no web fonts (the access point has no internet). Small enough to embed in the ESP32 firmware.

## Non-goals (v1)

- Custom colours, night mode, custom GIF upload, OTA. The API leaves room for them.
- Authentication. The page is on the local network only, like the clock itself.
- A shared `layout.json` for the letter grid. The layout stays duplicated in C++, Python and JS for now; follow-up.

## Anti-goals

- Platform `if`s in the frontend. Differences are expressed only as `capabilities`.
- A UI that lies: the face on the page shows what the device reports, not what the browser computes.

## Approaches considered

| Decision | Picked | Rejected and why |
|---|---|---|
| Frontend | One `web/` folder, vanilla JS, talks only to `window.api` | Separate pages per platform: would drift. Fork's HTML-in-C++-strings: unmaintainable. |
| ESP32 web server | ESP32Async/ESPAsyncWebServer (maintained fork) | Core `WebServer`: blocks while the GIF/tests run (multi-second loops). me-no-dev's original: abandoned. |
| ESP32 static files | Gzipped and embedded in firmware by a PlatformIO pre-build script | LittleFS image: a second artifact to flash and keep in sync, bad for OTA. |
| Pi web server | Python stdlib `http.server.ThreadingHTTPServer` in a thread next to the clock loop | Flask/aiohttp: new dependencies on a Pi Zero for a handful of routes. |
| Settings storage | ESP32 NVS (`Preferences`); Pi `/etc/wordclock.json` | |
| Pi time zone | System-wide via `timedatectl set-timezone` + `time.tzset()` (user decision) | Per-app `zoneinfo`: user prefers the whole Pi to follow the clock. |
| Pi Wi‑Fi / AP | `nmcli` (NetworkManager, Raspberry Pi OS Bookworm) | wpa_supplicant files: legacy. Captive-portal auto-open on Pi may need extra DNS config; acceptable for v1 to require typing the address. |
| Testing | Pi backend runs on a Mac with a fake display and fake system; one contract test script runs against any clock URL | ESP32 emulators: Wokwi can't forward HTTP without the paid gateway, QEMU has no Wi‑Fi. The ESP32's logic is plain C++ that also builds on a computer: unit tests and a simulator that the contract test runs against. The part that only exists on the chip (web server library, Wi‑Fi, flash storage, LEDs) is tested on real hardware. |

## API (v1)

All JSON. Errors: HTTP 4xx/5xx with `{"error": "<code>", "message": "<human text>"}`.

Every POST must be sent as `Content-Type: application/json`; anything else gets `415 {"error": "bad_content_type"}`. This stops other websites from changing the clock with a plain cross-site form/`text/plain` POST (a JSON POST needs a CORS preflight, which the clock never approves). Request bodies are at most 4 KB and must have a `Content-Length`; a body that stops arriving short of it gets `400 bad_json` after a few seconds. Methods other than GET, HEAD and POST get `405 method_not_allowed` in JSON. Two ESP32 exceptions, both from its web server library: a cut-short body and a method the library doesn't know (anything but GET, HEAD, POST, PUT, DELETE, PATCH, OPTIONS) close the connection without an answer.

The API answers only when the `Host` header is an IP address, `localhost`, the clock's hostname or `<hostname>.local` (any port); anything else gets `403 bad_host`, with a message that names the address that works (`Open the clock at http://<ip>/`). A trailing dot on the name is ignored. Without this, DNS rebinding would let a website on another name reach the clock as if it were the same site.

A GET for a page (not `/api/`) with any other `Host` is answered `302` to `http://<the address the request came in on>/`. That is what makes the captive portal work: the phone's check for `captive.apple.com` or `connectivitycheck.gstatic.com` lands on the clock's IP, where the API answers. It also covers router names such as `clock.fritz.box`.

Error codes. Both clocks must use exactly these; `tools/api_contract_test.py` checks every one it can provoke without changing Wi‑Fi or waiting out a timeout (all but `busy`, `length_required`, `internal` and the cut-short body):

| Status | `error` | When |
|---|---|---|
| 400 | `bad_json` | body is not a JSON object, `Content-Length` is not a number or is negative, or the body is cut short |
| 400 | `bad_value` | Wi‑Fi `ssid` not 1–32 bytes of UTF‑8, `password` neither empty (open network) nor 8–63 characters, brightness not a whole number 5–100, a wrong type, or control characters in any text |
| 400 | `bad_timezone` | a zone the clock can't use: on the Pi, a `name` not in its zone database; on the ESP32, a `posix` string it can't parse. Either clock also refuses a `posix` longer than 64 characters |
| 400 | `bad_test` | unknown test name |
| 403 | `bad_host` | see above |
| 404 | `not_found` | no such `/api/` address |
| 405 | `method_not_allowed` | the address exists but takes the other method, or the method is not GET, HEAD or POST |
| 409 | `busy` | `POST /api/wifi` while the previous change is still `connecting` |
| 411 | `length_required` | chunked body |
| 413 | `too_large` | body over 4 KB |
| 415 | `bad_content_type` | POST not sent as `application/json` |
| 500 | `internal` | anything unexpected; the clock logs it |

```
GET  /api/info
  -> { platform: "esp32"|"rpi", board, hostname, ap_ssid, version,
       capabilities: [ "wifi", "captive_portal", "timezone", "brightness", "tests", "reset_button" ],
       mode: "normal"|"setup" }
  # The page hides what a clock doesn't list: no "wifi" means no Change network button (a Pi without
  # NetworkManager), no "reset_button" means no hint about the BOOT button.

GET  /api/status
  -> { wifi: { ssid, ip, rssi },            # rssi in dBm, null if unknown
       timezone: { name, posix },           # name: IANA ("Europe/Warsaw"), posix: TZ string
       brightness: 5..100,
       uptime: seconds,
       time: "HH:MM",                       # device local time
       face: [ { word: "IT", color: "#rrggbb" }, ... ],   # the time as the LEDs show it; colours lowercase
       test: null | "leds"|"words"|"gif" }  # while a test runs, face keeps the time and the page plays the test itself
  # wifi.ssid and wifi.ip are null when not connected; timezone.posix is "" when the clock doesn't know it.

GET  /api/wifi/scan[?refresh=1]            # starts a scan if the last one is older than 15 s, or with ?refresh=1
  -> { status: "scanning" }                 # UI polls until done
  -> { status: "done", networks: [ { ssid, rssi, secure } ] }

POST /api/wifi        { ssid, password }    -> 202 { ok: true }
GET  /api/wifi/state  -> { state: "idle"|"connecting"|"connected"|"failed", ssid, ip }
  # POST /api/wifi sets "connecting" (with the new ssid) before it answers 202, and refuses with 409 busy
  # while a change is already "connecting". The device then tries the new network. If it can't join it
  # goes back to the previous one (normal mode) or stays in the access point (setup mode) and reports
  # "failed". The final state stays until the next change. The whole attempt, including the way back,
  # takes at most 75 s; the page waits up to 90 s and only accepts a state whose ssid is the one it sent.

POST /api/timezone    { name, posix }       -> { ok: true }
POST /api/brightness  { value: 5..100 }     -> { ok: true }
POST /api/test        { name: "leds"|"words"|"gif"|"resume" } -> { ok: true }
POST /api/setup/finish                      -> { ok: true }   # setup mode: close the AP after a short delay
```

Word ids are the firmware's: `IT IS FIFTEEN TWENTY TWENTYFIVE FIVE THIRTY TEN MINUTES PAST TO OCLOCK HOUR_1..HOUR_12`.

The frontend owns the city list with both IANA name and POSIX string (generated from tzdata), so each platform takes the field it needs: ESP32 `posix` (`configTzTime`), Pi `name` (`timedatectl`).

## Frontend

As in the approved prototype (`web/`): the page is the faceplate, the face mirrors the LEDs, setup is a 3-step flow.

- `api.js` implements `window.api` with `fetch`. `api-mock.js` is used when the page is opened from `file://` or with `?mock`; the prototype switcher only shows in mock mode.
- The face renders `status.face` (polled every 5 s, and right after actions). The local time computation stays only for the mock.
- Wi‑Fi change in normal mode: after POST the page polls `/api/wifi/state`. If the clock comes back with `failed`, show the error; if it disappears, tell the user it moved to the new network and where to open it (`hostname.local`).

## Raspberry Pi backend

- `clock_display_hal.py`: imports `board`/`neopixel` lazily; `FakeDisplayHAL` keeps pixels in memory (`--fake-display`).
- `settings.py`: JSON settings with defaults; CLI flags become defaults.
- `system.py`: Wi‑Fi scan/connect/state via `nmcli`, time zone via `timedatectl`; `FakeSystem` for development.
- `clock_controller.py`: owns the display, the word clock and tests; thread-safe; exposes face state.
- `web_server.py`: static files from `web/` + the API above.
- `main.py`: `--web-port` (default 80), `--web-root`, `--config`, `--dev` (fake display + fake system, port 8080).
- Python ≥ 3.9 (Pi Zero W, Raspberry Pi OS 32-bit), stdlib only for the new code. Tests with `unittest`.

## ESP32 backend (step 3)

- `Settings` (NVS) with `config.h` values as defaults.
- `WebApi` on ESPAsyncWebServer; gzipped `web/` embedded via `scripts/embed_web.py`.
- Wi‑Fi: STA with saved credentials → else `config.h` → else AP `WordClock-XXXX` + captive portal (step 4).
- Long-running work (GIF, tests) must not block the server; tests run as a state machine in `loop()`.

Added on 2026-12-01, so that the same binaries can later be installed from a browser and updated over Wi‑Fi without another cable flash:

- **One firmware per chip, not per board.** Builds for ESP32, ESP32‑S3 and ESP32‑C3. Dual-core ESP32 only (no ESP32‑SOLO), 4 MB flash or more, no PSRAM use, flash mode `dio`. Only the classic ESP32 has run on a real clock; S3 and C3 are "compiles, not tested on a clock" until someone does.
- **Partition table `min_spiffs`:** two app slots of 1.9 MB each. The default table's 1.25 MB slots would be 80% full with the web server in, and the table can only be changed with a cable.
- **`config.h` is optional.** Without it the firmware builds with no Wi‑Fi credentials, Europe/Warsaw and the chip's default LED pin (ESP32 and S3: 13; C3: 4, because 13 is a flash pin there). A `config.h` still overrides them. An old `config.h` (with `GMT_OFFSET_SEC`) stops the build with a message saying what to change, instead of silently moving the clock to another zone.
- **Names:** hostname `wordclock-xxxx` and `ap_ssid` `WordClock-XXXX`, where `xxxx` is the last two bytes of the MAC address. The clock answers at `http://wordclock-xxxx.local/` (mDNS).
- **Capabilities in step 3:** `wifi`, `timezone`, `brightness`, `tests`. `captive_portal` and `reset_button` come with step 4. `mode` is always `normal`.
- **Wi‑Fi no longer blocks the start.** The clock keeps trying its network in the background: while it is off the network it joins again every 30 s, the saved network and the one from `config.h` in turns (when they differ). The `config.h` network is used but not saved, so the saved one stays the first choice; this is the way to move a clock to a new router before step 4 brings the access point. A new network is saved only after the clock has joined it; a failed change goes back to the previous one. With no credentials at all the clock runs but is not reachable (the access point is step 4).
- **Before the first time sync** the LEDs stay dark, `face` is `[]` and `time` is `"00:00"`.
- **Brightness** defaults to 100, as the firmware has always run. The serial log moves from 9600 to 115200 baud.

## Order of work

1. API spec (this doc) + contract test script `tools/api_contract_test.py`.
2. Pi backend + frontend on the real API, testable locally with `--dev`.
3. ESP32 backend: embedded page, API, NVS settings.
4. Access point + first setup on both platforms.

Each step is its own PR.

## Left to the builder

Exact polling intervals, error copy, file layout inside each backend, how tests are scheduled on each platform.
