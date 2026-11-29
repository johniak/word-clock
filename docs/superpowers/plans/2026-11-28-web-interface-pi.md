# Web interface: API contract + Raspberry Pi backend — Implementation Plan

**Status:** done in PR #19. This is the plan as it was carried out; for how the clock behaves now, read the spec.

**Goal:** Serve the approved `web/` interface from the Raspberry Pi clock with the real JSON API, runnable on a Mac with `--dev`, plus a contract test any clock (Pi or ESP32) must pass.

**Architecture:** The Pi process gets a `ClockController` (owns display, word clock, tests, brightness; one background thread) and a stdlib `ThreadingHTTPServer` that serves `web/` and `/api/*`. Platform effects (Wi‑Fi, time zone) go through a `System` interface with an `nmcli`/`timedatectl` implementation and a fake. The frontend swaps the mock for `api.js` and renders the face from the device.

**Tech Stack:** Python ≥ 3.9 stdlib (+ existing Pillow, adafruit neopixel on device), vanilla JS, `unittest`.

**Spec:** `docs/superpowers/specs/2026-11-28-web-interface-design.md`

## Global Constraints

- Python ≥ 3.9: `from __future__ import annotations`, no `match`, no new pip dependencies.
- Pi modules use flat imports (`from settings import Settings`), run from `raspberry-pi/src/wordclock`.
- Tests: `python3 -m unittest discover -s raspberry-pi/tests -v`; tests insert `raspberry-pi/src/wordclock` into `sys.path`.
- API shapes exactly as in the spec's "API (v1)" section. Errors: `{"error": code, "message": text}`.
- Brightness is an int 5..100 in the API; NeoPixel brightness = value / 100.
- Word ids: `IT IS FIFTEEN TWENTY TWENTYFIVE FIVE THIRTY TEN MINUTES PAST TO OCLOCK HOUR_1..HOUR_12`.
- Frontend: no CDN, no build step. Mock only on `file://` or `?mock`.
- Version string comes from repo-root `VERSION` (`1.0.0`).

## Review Focus

- Malformed POST bodies (not JSON, missing fields, brightness 0 or "abc") → 400 with error JSON, server keeps running. Test in Task 6.
- Path traversal on static files (`/../../etc/passwd`, `/%2e%2e/`) → 404. Test in Task 6.
- Test started while another runs, and "resume" when nothing runs → no crash, latest wins. Test in Task 5.
- Time zone not in the system list (`Mars/Base`) → 400, settings unchanged. Test in Task 5 (`FakeSystem` rejects unknown names like `timedatectl` does).
- Settings file missing or corrupt JSON → defaults, file rewritten on next save. Test in Task 3.

---

### Task 1: Pure clock logic and face state

**Files:**
- Modify: `raspberry-pi/src/wordclock/word_clock.py`
- Test: `raspberry-pi/tests/test_word_clock.py`

**Interfaces:**
- Produces: `words_for(hour24: int, minute: int) -> list[str]` (same rules as today, incl. OCLOCK for minute < 5, `TO` adds an hour); `WordClock.face -> list[dict]` (`[{"word": "IT", "color": "#rrggbb"}]`, what was last shown); `WordClock.display_time(now: datetime | None = None, force: bool = False)`.

- [x] Test: `words_for(22, 49) == ["IT","IS","FIFTEEN","MINUTES","TO","HOUR_11"]`, `words_for(0, 2) == ["IT","IS","OCLOCK","HOUR_12"]`, `words_for(11, 35)` ends with `HOUR_12`, `words_for(12, 30)` has `THIRTY` and `PAST`.
- [x] Test with a `FakeDisplayHAL` (Task 2): after `display_time(now)`, `face` words equal `words_for` and every color is `#rrggbb`; calling again in the same minute keeps colors; `force=True` re-shows.
- [x] Implement; keep the hourly GIF behaviour; drop the duplicate OCLOCK highlight.
- [x] Run tests, commit.

### Task 2: Display HAL that runs without hardware

**Files:**
- Modify: `raspberry-pi/src/wordclock/clock_display_hal.py`
- Test: `raspberry-pi/tests/test_display_hal.py`

**Interfaces:**
- Produces: `ClockDisplayHAL(board_pin: str, brightness: float)` (imports `board`/`neopixel` inside `__init__`); `FakeDisplayHAL(brightness: float = 0.5)` with `.pixels: list[tuple]` and `.shown: list[tuple]` (copy at last `show()`); both have `set_brightness(value: float)`, `display_word`, `set_pixel`, `clear_pixels`, `show`, `led_index(x, y)`.

- [x] Test: importing the module on a Mac works; `FakeDisplayHAL().led_index(0, 0) == 131`, `led_index(0, 1) == 108`, `led_index(11, 10) == 0`; `display_word("IT", (255,0,0))` then `show()` lights indexes 130–131 in `shown`.
- [x] Implement, run, commit.

### Task 3: Settings

**Files:**
- Create: `raspberry-pi/src/wordclock/settings.py`
- Test: `raspberry-pi/tests/test_settings.py`

**Interfaces:**
- Produces: `Settings(path: str, defaults: dict)`; `.get(key)`, `.update(**values)` (saves atomically: write tmp + `os.replace`). Keys: `brightness` (int), `timezone` (`{"name","posix"}` or None).

- [x] Tests: missing file → defaults; corrupt JSON → defaults and next `update` rewrites valid JSON; `update(brightness=40)` persists across a new `Settings` on the same path.
- [x] Implement, run, commit.

### Task 4: System (Wi‑Fi, time zone)

**Files:**
- Create: `raspberry-pi/src/wordclock/system.py`
- Test: `raspberry-pi/tests/test_system.py`

**Interfaces:**
- Produces: `class System` with `wifi_status() -> dict` (`ssid, ip, rssi`), `start_scan()`, `scan_result() -> list[dict] | None` (None while scanning), `connect_wifi(ssid, password)` (non-blocking, background thread), `wifi_state() -> dict` (`state, ssid, ip`), `timezone() -> str`, `set_timezone(name: str)` (raises `ValueError` for unknown), `hostname() -> str`. `NmcliSystem(System)` and `FakeSystem(System)`. Helper `parse_nmcli_scan(text: str) -> list[dict]` for `nmcli -t -f SSID,SIGNAL,SECURITY dev wifi list`.
- nmcli SIGNAL is 0–100 %; convert to dBm with `rssi = signal // 2 - 100`. Dedupe SSIDs keeping the strongest, drop empty SSIDs. Escaped `\:` in SSIDs must survive.
- Connect: `nmcli --wait 30 dev wifi connect <ssid> password <pw>`; on failure re-activate the previous connection (`nmcli --wait 20 con up id <prev>`) and set state `failed`. A second connect while one runs raises `WifiBusy` (API: 409). Time zone: `timedatectl set-timezone`, then `time.tzset()`.

- [x] Tests: `parse_nmcli_scan("Home\\:Net:80:WPA2\nHome\\:Net:40:WPA2\n:70:WPA2\nCafe:30:\n")` → `[{"ssid":"Home:Net","rssi":-60,"secure":True},{"ssid":"Cafe","rssi":-85,"secure":False}]`; `FakeSystem.set_timezone("Mars/Base")` raises `ValueError`; `FakeSystem.connect_wifi` with password shorter than 8 ends `failed`, otherwise `connected`.
- [x] Implement, run, commit.

### Task 5: Clock controller

**Files:**
- Create: `raspberry-pi/src/wordclock/clock_controller.py`
- Test: `raspberry-pi/tests/test_clock_controller.py`

**Interfaces:**
- Consumes: Tasks 1–4.
- Produces: `ClockController(hal, word_clock, settings, system, gif_path: str | None, tick: float = 1.0)`; `.start()` / `.stop()` (thread); `.status() -> dict` (spec `/api/status` shape); `.set_brightness(value: int)` (ValueError outside 5..100); `.set_timezone(name: str, posix: str)`; `.run_test(name: str)` (`leds`, `words`, `gif`, `resume`; ValueError otherwise); `.current_test -> str | None`.
- Tests run in the controller thread as interruptible generators; a new test cancels the running one; when a test ends the time is shown with `force=True`. Test durations scale by a `speed` constructor arg (default 1.0) so unit tests run fast.

- [x] Tests: `set_brightness(4)` raises; `set_brightness(40)` → hal brightness 0.4 and settings saved; `run_test("leds")` then `run_test("words")` → `current_test == "words"`; `run_test("resume")` with nothing running is fine; after a test finishes `current_test is None` and `face` is the time; `set_timezone("Mars/Base", "")` raises and settings unchanged.
- [x] Implement, run, commit.

### Task 6: Web server

**Files:**
- Create: `raspberry-pi/src/wordclock/web_server.py`
- Test: `raspberry-pi/tests/test_web_server.py`

**Interfaces:**
- Consumes: `ClockController`, `System`, `Settings`.
- Produces: `make_server(controller, system, web_root: str, port: int, info: dict) -> ThreadingHTTPServer`; routes as in the spec; `/api/setup/finish` returns `{ok: true}` (AP comes in step 4).
- Static: `index.html` for `/`, content types for html/css/js/json/svg, `Cache-Control: no-cache`; resolve with `os.path.realpath` and refuse anything outside `web_root`.

- [x] Tests (server on port 0 in a thread, `urllib`): `GET /api/info` has all keys; `POST /api/brightness` `{"value": 30}` → status shows 30; body `abc` → 400 `bad_json`; `{"value": 0}` → 400 `bad_value`; `GET /../../etc/passwd` and `/%2e%2e/%2e%2e/etc/passwd` → 404; `GET /` → 200 html; unknown `/api/nope` → 404 JSON.
- [x] Implement, run, commit.

### Task 7: Wire up main, install script, contract test

**Files:**
- Modify: `raspberry-pi/src/wordclock/main.py`, `docs/installation_raspberry.md` (`install.sh` needed no change: the page is on port 80 by default)
- Create: `VERSION`, `tools/api_contract_test.py`

**Interfaces:**
- `main.py` flags: `--pin` (required unless `--dev`), `--brightness` (default 0.05 as before, initial setting only), `--gif`, `--config` (default `/etc/wordclock.json`, `--dev`: `./wordclock-dev.json`), `--web-root` (default repo `web/`), `--web-port` (default 80, `--dev`: 8080), `--dev` (fake HAL + FakeSystem).
- `tools/api_contract_test.py BASE_URL [--write]`: stdlib only; checks shapes of info/status/scan (polls up to 20 s), brightness round trip (restores), timezone round trip only with `--write`, tests start + resume, error shapes for bad input. Exit 1 on any failure, prints each check.

- [x] Run `python3 raspberry-pi/src/wordclock/main.py --dev` and `python3 tools/api_contract_test.py http://localhost:8080 --write` → all checks pass.
- [x] Update the docs (how to open the page, `--dev`).
- [x] Commit.

### Task 8: Frontend on the real API

**Files:**
- Create: `web/api.js`, `web/timezones.js`, `tools/gen_timezones.py`
- Modify: `web/index.html`, `web/app.js`, `web/api-mock.js`

**Interfaces:**
- `window.api` (both real and mock): `info()`, `status()`, `scan() -> {status, networks}`, `saveWifi({ssid,password})`, `wifiState()`, `saveTimezone({name, posix})`, `setBrightness(value)`, `test(name)`, `finishSetup()`. Real one throws `ApiError {status, code, message}` on non-2xx.
- `tools/gen_timezones.py` reads `/usr/share/zoneinfo/<name>` TZif footer → writes `web/timezones.js` with `window.TIMEZONES = [[city, iana, posix], ...]` for the prototype's 45 cities.
- `api.js` loads `api-mock.js` (sync `document.write` is not allowed; use a dynamic `<script>` and an `api.ready` promise) when `location.protocol === "file:"` or `?mock` is present; the prototype switcher is hidden otherwise.
- Face: render `status.face` with exact hex colors (`--c: #rrggbb`); poll status every 5 s; after brightness/time zone/test actions refresh immediately; while `status.test` is set, keep the local test animation.
- Wi‑Fi change: POST, then poll `wifiState()` each second for up to 90 s, taking only an answer for the requested SSID; `failed` → error under the form; while the clock doesn't answer, say it left to try the network and comes back if it can't join; no answer for the whole time → "The clock is joining <ssid>… open it at <hostname>.local".

- [x] Open via `--dev` server, click through all flows in headless Chrome harness, no console errors; `file://` still shows the mock.
- [x] Run the contract test again, commit.

### Task 9: README credit and PR

- [x] README: "Web interface" section (what it does, how to open it, credit to bmellink with link to #11).
- [x] Full test run, contract test, push branch, open PR (steps 1–2), link issue #11.
