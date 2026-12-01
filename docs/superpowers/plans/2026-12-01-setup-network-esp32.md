# ESP32 setup network (step 4, part 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The ESP32 clock opens its own open Wi‑Fi network `WordClock-XXXX` with a captive portal when it has no network, after 3 minutes without one, or when BOOT is held 3 s, and closes it again once it is back on a network.

**Architecture:** The rules (when to open, retry, close) go into `wc::Wifi` in `lib/clockcore`, tested on a computer against `FakeRadio`. `wc::Radio` gains four calls for the access point; `EspRadio` implements them with `WiFi.softAP` + the core's `DNSServer`. A small `wc::HoldButton` turns the BOOT pin into one "held 3 s" event. `App`/`Api` expose the mode, `setup/finish` and the forget action.

**Tech Stack:** C++17, PlatformIO (`native` Unity tests, `sim`, chip envs), Arduino-ESP32 2.0.17 (`WiFi`, `DNSServer`).

**Spec:** `docs/superpowers/specs/2026-11-28-web-interface-design.md`, section "Access point and first setup (step 4)".

## Global Constraints

- Setup network: `ap_ssid` (`WordClock-XXXX`), open, no password. `/api/info` `mode` is `"setup"` exactly while it is up.
- Opens: at start with no network at all; after 3 minutes in a row without an address outside a Wi‑Fi change; on BOOT held 3 s (forgets the network saved from the page, not the `config.h` one).
- While open: retry the old network (saved and `config.h` in turns) every 5 minutes, only with no device connected; the radio's own reconnect is off.
- A failed change in setup mode: `failed`, stays in setup, no way back.
- Closes: `setup/finish` while on a network, after ~3 s (without a network: `ok`, no change); or on a network with no device connected for 60 s.
- Capabilities add `captive_portal` and `reset_button`.
- BOOT pin: GPIO 0 on ESP32 and ESP32‑S3, GPIO 9 on ESP32‑C3.
- Radio calls only on the loop task; web-task actions leave flags (as today).
- Desktop page layout is not changed.

## Review Focus

1. A phone connected to the setup network while a retry is running: the retry must stop at once (it moves the channel under the phone).
2. A clock on its `config.h` network after BOOT: the saved network is forgotten, but the `config.h` one is still retried, also once the setup network has closed (today `stayOnline` returns early when the saved ssid is empty).
3. The 3‑minute count must not run during a change and must restart after one, so a failed change in normal mode does not open the setup network right after it.
4. `millis()` wrap: all new timers use `uint32_t(now - then)`.
5. A `setup/finish` that arrives while a change is still connecting: ignored (no network yet), the page will not send it then anyway.

---

### Task 1: HoldButton

**Files:**
- Create: `esp/wordclock/lib/clockcore/src/hold_button.h`, `hold_button.cpp`
- Test: `esp/wordclock/test/test_button/test_main.cpp`

**Interfaces:**
- Produces: `class wc::HoldButton { static constexpr uint32_t HOLD_MS = 3000; bool update(bool pressed, uint32_t nowMs); }` — true exactly once per press, when it has been held `HOLD_MS`; must be released before it can fire again.

- [ ] **Step 1: Write failing tests** `test_fires_once_after_three_seconds` (pressed from 0: false at 2990, true at 3000, false at 5000), `test_short_press_does_nothing` (pressed 0–2000, released, pressed again 2100–4000 → never true), `test_must_be_released_to_fire_again` (fire, keep holding 10 s → no second true; release, press 3 s → true), `test_works_across_millis_wrap` (press at 0xFFFFF000).
- [ ] **Step 2:** `pio test -e native -f test_button` → FAIL (no `hold_button.h`).
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `pio test -e native -f test_button` → 4 PASS.
- [ ] **Step 5:** Commit `ESP32: a button held for 3 seconds`.

### Task 2: Setup network rules in Wifi

**Files:**
- Modify: `lib/clockcore/src/wifi_rules.h/.cpp`, `test/support/fakes.h`
- Test: `test/test_wifi/test_main.cpp`

**Interfaces:**
- `wc::Radio` gains (all loop task):
  `virtual void openAccessPoint(const std::string &ssid) = 0;` — open network next to the station link, every DNS name answered with the clock, radio's own reconnect off;
  `virtual void closeAccessPoint() = 0;` — station only, reconnect back on;
  `virtual int accessPointClients() = 0;`
  `virtual void stopJoining() = 0;` — drops the link or the attempt and forgets it.
- `wc::Wifi` gains: constants `SETUP_AFTER_MS = 180000`, `SETUP_RETRY_MS = 300000`, `SETUP_TRY_MS = 30000`, `SETUP_IDLE_MS = 60000`, `FINISH_DELAY_MS = 3000`;
  `void accessPoint(const std::string &ssid);` (before `begin()`; empty = never opens, which keeps every existing test unchanged);
  `bool setupMode() const;` `void finishSetup(uint32_t nowMs);` `void forget(uint32_t nowMs);` (both only record; `step()` acts).
- `FakeRadio` gains `bool apOpen; std::string apSsid; int apClients; int stopJoins;` implementing the four calls (`accessPointClients()` is 0 while closed; `stopJoining()` drops link and pending join).

Rules (`step()`): forget → `saveWifi(store, "", "")`, clear saved ssid/password and the remembered working network, end any change stage, `stopJoining()`, open. Closed: open when `!connected` and `uint32_t(now - lastOnlineMs_) >= SETUP_AFTER_MS`, where `lastOnlineMs_` is reset while connected and while a change stage runs. Open: no `stayOnline`; track last time a client was seen (starts at opening); retry next network (saved / `config.h` in turns, through one helper also used by `stayOnline`, so an empty saved ssid with a `config.h` network still rejoins) when no change, no scan, no client and `SETUP_RETRY_MS` since opening or the last try; a retry not joined after `SETUP_TRY_MS`, or one a client appears during, gets `stopJoining()`; a change in `Trying` that times out while open → `failed`, `stopJoining()`, no `GoingBack`; close when finish is due and connected, or connected, no change running and no client for `SETUP_IDLE_MS`.

- [ ] **Step 1: Write failing tests** (rig gets `wifi.accessPoint("WordClock-TEST")`; "router off" = removing "Home" from `radio.networks` and `radio.drop()`):
  `test_no_network_opens_setup_at_start` (empty saved ssid: `setupMode()`, `radio.apOpen`, `apSsid == "WordClock-TEST"`, no joins);
  `test_without_a_name_setup_never_opens`;
  `test_lost_network_opens_setup_after_three_minutes` (closed at +179 s, open at +181 s);
  `test_failed_change_in_normal_mode_does_not_open_setup_early` (offline count restarts after the change);
  `test_setup_retries_every_five_minutes_only_without_clients` (apClients 1 for 10 min → no new joins; 0 → one join within 5 min);
  `test_retry_that_fails_stops_joining` (`stopJoins` up after 30 s);
  `test_client_arriving_mid_retry_stops_it`;
  `test_router_back_closes_setup_a_minute_after_last_client`;
  `test_change_in_setup_saves_and_finish_closes_after_three_seconds` (open at +2 s, closed at +3.5 s);
  `test_finish_without_network_changes_nothing`;
  `test_failed_change_in_setup_stays_in_setup` (`failed`, `setupMode()`, last join is the tried network);
  `test_phone_connected_keeps_setup_open` (connected, apClients 1, 2 min → still open);
  `test_forget_drops_saved_network_and_opens_setup` (`stored() == "\n"`, not connected);
  `test_forget_keeps_config_network_for_retries` (`fallback("Cafe", ...)`; after forget and 5 min with no client, last join "Cafe"; it joins, setup closes after 60 s, and a later drop rejoins "Cafe" within 30 s).
- [ ] **Step 2:** `pio test -e native -f test_wifi` → new tests FAIL (compile errors first: add the fake members and declarations, then real failures).
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `pio test -e native` → all PASS (old 34 Wi‑Fi tests unchanged).
- [ ] **Step 5:** Commit `ESP32: the rules for the clock's own setup network`.

### Task 3: App and API

**Files:**
- Modify: `lib/clockcore/src/app.h/.cpp`, `api.cpp`, `test/support/fakes.h` (`ClockRig` takes optional defaults)
- Test: `test/test_app/test_main.cpp`, `test/test_api/test_main.cpp`

**Interfaces:**
- `App`: `void setupNetworkName(const std::string &ssid);` (before `begin()`), `bool setupMode();`, `void finishSetup(uint32_t nowMs);`, `void forgetWifi(uint32_t nowMs);` — any task, under the lock.
- `Api`: `/api/info` `mode` from `app_.setupMode()`; capabilities `wifi, captive_portal, timezone, brightness, tests, reset_button`; `/api/setup/finish` calls `app_.finishSetup(nowMs)`.

- [ ] **Step 1: Failing tests:** test_app `test_clock_without_network_starts_in_setup_mode`, `test_forget_wifi_opens_setup_mode`; test_api `test_info_reports_setup_mode_and_capabilities` (mode `"setup"`, both new capabilities), `test_setup_finish_closes_the_setup_network` (no-network rig, POST wifi Cafe, run until connected, POST `/api/setup/finish` → 200 `{"ok":true}`, run 4 s → info mode `"normal"`).
- [ ] **Step 2:** `pio test -e native` → those FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `pio test -e native` → all PASS.
- [ ] **Step 5:** Commit `ESP32: setup mode in the API`.

### Task 4: On the chip

**Files:**
- Modify: `src/EspRadio.h/.cpp`, `src/defaults.h`, `src/main.cpp`

**Interfaces:**
- Consumes: Task 2's `Radio` calls, Task 1's `HoldButton`, Task 3's `App` calls.
- `EspRadio`: `openAccessPoint` = `setAutoReconnect(false)`, `WiFi.mode(WIFI_AP_STA)`, `WiFi.softAP(ssid)`, `dns_.start(53, "*", WiFi.softAPIP())`; `closeAccessPoint` = `dns_.stop()`, `WiFi.softAPdisconnect(true)`, `WiFi.mode(WIFI_STA)`, `setAutoReconnect(true)`; `accessPointClients` = `WiFi.softAPgetStationNum()`; `stopJoining` = `WiFi.disconnect(false, true)`; new `void service()` = `dns_.processNextRequest()` while open.
- `defaults.h`: `BOOT_PIN` 9 on `CONFIG_IDF_TARGET_ESP32C3`, else 0.
- `main.cpp`: `pinMode(BOOT_PIN, INPUT_PULLUP)`; `app.setupNetworkName(apSsid)` before `app.begin`; loop: `radio.service()`, `if (button.update(digitalRead(BOOT_PIN) == LOW, now)) app.forgetWifi(now);`; serial line when the setup network opens/closes.

- [ ] **Step 1:** `pio run -e esp32 -e esp32s3 -e esp32c3` → SUCCESS, each image under 1.9 MB.
- [ ] **Step 2:** Commit `ESP32: the setup network and BOOT button on the chip`.

### Task 5: Simulator, CI, docs

**Files:**
- Modify: `sim/main.cpp`, `scripts/test_sim.py`, `.github/workflows/ci.yml`, `docs/installation_esp32.md`, spec status line

- [ ] **Step 1: Failing test** in `test_sim.py`: class `SetupModeTest` (skipped with `CLOCK_URL`) starts the simulator with `--setup`; `/api/info` mode `"setup"`; POST `/api/wifi` `{"ssid":"Pracownia","password":"pracownia1"}` → poll `/api/wifi/state` until `connected`; POST `/api/setup/finish`; within 6 s mode `"normal"`.
- [ ] **Step 2:** `pio run -e sim && python3 -m unittest esp/wordclock/scripts/test_sim.py` → FAIL.
- [ ] **Step 3:** Sim: `--setup` anywhere in argv → defaults with no network; `setupNetworkName("WordClock-SIM")`; `radio.apClients = 1` (a phone is on it, so it never closes by itself or retries). Positional port/address ignore the flag.
- [ ] **Step 4:** Same command → PASS; contract test also against `--setup` sim in CI (second sim on 8082).
- [ ] **Step 5:** Docs: installation page section "The clock's own network" (when it opens, BOOT 3 s, captive page, closing); spec status line. Commit `ESP32: setup mode in the simulator, CI and docs`.

## Done when

Host tests, sim tests, contract test (both modes) and three chip builds pass in CI. On a real ESP32 (not available in this session; listed in the PR): spec's step‑4 "Done when (hardware)" list.
