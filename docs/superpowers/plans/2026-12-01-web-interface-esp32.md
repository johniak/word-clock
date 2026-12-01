# Web interface: ESP32 backend — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The ESP32 clock serves the same `web/` page and JSON API as the Raspberry Pi, keeps its settings in flash, and builds for ESP32, ESP32‑S3 and ESP32‑C3 from one source tree.

**Architecture:** Everything that decides behaviour (routing, validation, the face, the tests, the Wi‑Fi change rules) is plain C++17 in `esp/wordclock/lib/clockcore`, with no Arduino includes. It is unit-tested on the computer and also built into a small simulator (`sim/`) that `tools/api_contract_test.py` runs against. `src/` holds only thin adapters to the chip: ESPAsyncWebServer, `WiFi`, `Preferences`, NeoPixel, the GIF decoder.

**Tech Stack:** PlatformIO, `espressif32@6.12.0` (Arduino core 2.0.17), ESP32Async/ESPAsyncWebServer 3.12.1 + AsyncTCP 3.6.1, ArduinoJson 7, Unity (native tests), Python 3 for build scripts.

**Spec:** `docs/superpowers/specs/2026-11-28-web-interface-design.md` (API, error table, "ESP32 backend (step 3)")

## Global Constraints

- API shapes, status codes and error codes exactly as in the spec. Error bodies: `{"error": code, "message": text}`. Use the Pi's message texts (`raspberry-pi/src/wordclock/web_server.py`).
- The Pi is the reference for behaviour. Where this plan is silent, do what `web_server.py`, `clock_controller.py` and `system.py` do.
- `lib/clockcore` includes only the C++ standard library and ArduinoJson. No `Arduino.h`, no `String`.
- All `Display` and `Radio` calls happen on the loop task. Web handlers run on another task: they only call `App`'s public methods, which lock `App`'s one `std::mutex`.
- Time differences use unsigned 32-bit milliseconds: `uint32_t(now - start) >= wait`. Never compare absolute values (`millis()` wraps after 49 days).
- PlatformIO envs: `esp32` (board `esp32dev`), `esp32s3` (`esp32-s3-devkitc-1`), `esp32c3` (`esp32-c3-devkitm-1`), `native` (unit tests), `sim`. All three chip envs: `board_build.partitions = min_spiffs.csv`, `board_upload.flash_size = 4MB`, `board_build.flash_mode = dio`, `monitor_speed = 115200`. `default_envs = esp32`.
- Firmware must stay under 1,572,864 bytes (80% of a 1.9 MB slot) on every chip.
- Limits: body 4096 bytes; SSID 1–32 bytes; password empty or 8–63 characters; brightness whole number 5–100; POSIX TZ at most 64 characters; scan fresh for 15 s after it finished.
- Wi‑Fi change timing: start 1 s after the POST (so the `202` gets out), try the new network 30 s, try the previous one 20 s. `failed` is reported after the way back. Total under 75 s.
- Test timings as on the Pi: `leds` 16 ms per LED with a 12-LED trail in red/green/blue by row, then red, green, blue, white fills at level 38 (15% of 255) for 550 ms each; `words` 420 ms per word in reading order; `gif` 4000 ms of frames, or without a GIF 8 heartbeats (big 520 ms, small 300 ms).
- Version comes from repo-root `VERSION`. Run commands from `esp/wordclock` with `~/.platformio/penv/bin/pio` unless `pio` is on the PATH.

## Review Focus

- Every `posix` string in `web/timezones.js` (29 distinct, including `<+03>-3`, `IST-5:30`, `EET-2EEST,M4.5.5/0,M10.5.4/24`) is accepted; `not a zone`, an empty string and a 65-character string are refused. Test in Task 3.
- A wrong Wi‑Fi password: back on the previous network, `failed` reported within 75 s, saved credentials untouched. Also when the network is the one the clock is already on: step 3 has no access point, so a wrong password saved there would need a cable. Tests in Task 5.
- No credentials anywhere: `begin()` and `step()` never join, never block, state stays `idle`. Test in Task 5.
- A `/api/status` poll arriving while a POST body is still being received must not corrupt that body. Each request owns its body (Task 8's `HttpServer`); Task 7's `test_sim.py` sends both at once, against the simulator and, with a URL, against a real clock.
- Stored settings that fail validation (brightness 0, a 70-character zone, a 40-byte SSID) fall back to the default for that key only. Test in Task 4.

---

### Task 1: Build layout and the word logic

**Files:**
- Modify: `esp/wordclock/platformio.ini`, `esp/wordclock/.gitignore` (add `src/web_assets.h`, `src/version.h`)
- Create: `esp/wordclock/lib/clockcore/library.json` (`{"name":"clockcore","version":"1.0.0","dependencies":{"bblanchon/ArduinoJson":"^7"}}`)
- Create: `esp/wordclock/lib/clockcore/src/words.h`, `words.cpp`
- Test: `esp/wordclock/test/test_words/test_main.cpp`

**Interfaces:**
- Produces (namespace `wc`, used by every later task):
  ```cpp
  constexpr int WIDTH = 12, HEIGHT = 11, NUM_LEDS = 132;
  struct WordSpan { const char *word; uint8_t start, end; };      // LED indexes, inclusive
  extern const WordSpan WORDS_TO_LEDS[24];                        // values from ClockDisplayHAL.cpp
  const WordSpan *findWord(const std::string &word);              // nullptr if unknown
  std::vector<std::string> wordsFor(int hour24, int minute);      // Pi word_clock.words_for
  int ledIndex(int x, int y);                                     // (0,0) top-left; -1 outside the face
  std::vector<std::string> wordsInReadingOrder();                 // Pi clock_controller reading_position; stable sort,
                                                                  // ties keep the Pi's WORDS_TO_LEDS order
  ```

- [ ] **Step 1: platformio.ini.** Envs and options from Global Constraints. Chip envs share `lib_deps`: `adafruit/Adafruit NeoPixel`, `bitbank2/AnimatedGIF`, `ESP32Async/ESPAsyncWebServer@3.12.1`, `ESP32Async/AsyncTCP@3.6.1`, `bblanchon/ArduinoJson@^7`. `native`: `platform = native`, `build_flags = -std=gnu++17`, `test_framework = unity`, `build_src_filter = -<*>`. `sim`: `platform = native`, `build_flags = -std=gnu++17 -pthread`, `build_src_filter = -<*> +<../sim/>`.
- [ ] **Step 2: Write the failing tests.**
  ```cpp
  // wordsFor
  expect(wordsFor(12, 0)  == {"IT","IS","OCLOCK","HOUR_12"});
  expect(wordsFor(0, 4)   == {"IT","IS","OCLOCK","HOUR_12"});
  expect(wordsFor(13, 5)  == {"IT","IS","FIVE","MINUTES","PAST","HOUR_1"});
  expect(wordsFor(9, 34)  == {"IT","IS","THIRTY","MINUTES","PAST","HOUR_9"});
  expect(wordsFor(9, 35)  == {"IT","IS","TWENTYFIVE","MINUTES","TO","HOUR_10"});
  expect(wordsFor(23, 59) == {"IT","IS","FIVE","MINUTES","TO","HOUR_12"});
  expect(wordsFor(12, 45) == {"IT","IS","FIFTEEN","MINUTES","TO","HOUR_1"});
  // layout
  expect(findWord("IT")->start == 130 && findWord("IT")->end == 131);
  expect(findWord("DISCO") == nullptr);
  expect(ledIndex(0, 0) == 131 && ledIndex(11, 0) == 120 && ledIndex(0, 1) == 108 && ledIndex(11, 10) == 0);
  expect(ledIndex(12, 0) == -1 && ledIndex(0, 11) == -1);
  expect(wordsInReadingOrder().front() == "IT" && wordsInReadingOrder()[1] == "IS" && wordsInReadingOrder().size() == 24);
  expect(wordsInReadingOrder().back() == "OCLOCK");
  ```
- [ ] **Step 3: Run.** `pio test -e native -f test_words` → Expected: FAIL (`words.h` not found).
- [ ] **Step 4: Implement `words.h`/`words.cpp`.**
- [ ] **Step 5: Run.** `pio test -e native -f test_words` → Expected: PASSED.
- [ ] **Step 6: Commit** `ESP32: build for three chips, word logic as testable C++`.

### Task 2: The face and the tests

**Files:**
- Create: `lib/clockcore/src/display.h`, `face.h`, `face.cpp`, `tests.h`, `tests.cpp`
- Test: `test/test_face/test_main.cpp`, `test/support/fakes.h` (shared fakes; add `-I test/support` to the `native` and `sim` build flags)

**Interfaces:**
- Consumes: Task 1.
- Produces:
  ```cpp
  struct Display {                                   // loop task only
    virtual void setPixel(int index, uint32_t rgb) = 0;   // 0xRRGGBB; ignores an index outside 0..131
    virtual void fill(uint32_t rgb) = 0;
    virtual void show() = 0;
    virtual void setBrightness(int percent) = 0;          // 5..100
    virtual ~Display() {}
  };
  extern const uint32_t COLORS[8];                   // values from WordClock.cpp
  using ColorPicker = std::function<uint32_t()>;
  struct FaceWord { std::string word; uint32_t rgb; };
  class Face {
   public:
    Face(Display &d, ColorPicker pick);
    void show(int hour24, int minute, bool force);   // draws only when the words change or force is set;
                                                     // new colours only when the words change
    void blank();                                    // LEDs off, words() empty
    const std::vector<FaceWord> &words() const;      // what the LEDs show
  };
  enum class Test { None, Leds, Words, Gif };
  struct GifSource {                                 // loop task only
    virtual bool available() = 0;
    virtual void restart() = 0;
    virtual int drawFrame(Display &d) = 0;           // draws and shows one frame; returns ms to hold it (>= 1)
    virtual ~GifSource() {}
  };
  class TestRunner {
   public:
    TestRunner(Display &d, ColorPicker pick, GifSource *gif);   // gif may be nullptr
    void start(Test t, uint32_t nowMs);              // replaces a running test
    void stop();
    Test current() const;
    bool step(uint32_t nowMs);                       // draws the next frame when it is due;
                                                     // returns false once, when the test has just ended
  };
  ```
  `fakes.h`: `FakeDisplay` (132-element `pixels`, `shows` counter, `brightness`), `FakeGif` (configurable `frames`, `holdMs`).

- [ ] **Step 1: Write the failing tests.**
  - `face_draws_once_per_change`: `show(13,5,false)` twice → `display.shows == 1`; `words()` is `FIVE MINUTES PAST HOUR_1` after `IT IS`; LEDs 130–131 lit, LED 0 dark.
  - `force_keeps_colours`: picker returns a counter; `show(13,5,false)` then `show(13,5,true)` → same `rgb` per word, `shows == 2`.
  - `new_words_new_colours`: `show(13,5)` then `show(13,10)` → picker called again for every word.
  - `blank_clears`: after `blank()`, all pixels 0 and `words().empty()`.
  - `leds_test_timing`: start `Leds` at t=0; stepping every 1 ms up to t=16·132 lights each index in order, pixel `i-12` is off again, colours by `(i/12)%3` = red, green, blue; then four fills `0x260000`, `0x002600`, `0x000026`, `0x262626` 550 ms apart; `step` returns false at `16*132 + 4*550` ms and `current() == Test::None`.
  - `words_test_order`: 24 frames 420 ms apart, each lights exactly one word's LEDs, in `wordsInReadingOrder()`.
  - `gif_test_runs_4_seconds`: `FakeGif` with `holdMs = 100` → ends at 4000 ms, `drawFrame` called 40 times, `restart()` once.
  - `gif_test_without_gif_beats`: no GIF → 8 frames at holds 520, 300, …; LED `ledIndex(5,10)` red on the first frame; ends at `4*(520+300)` ms.
  - `start_replaces_running_test`, `stop_ends_it` (`current() == None`, `step` returns false once).
- [ ] **Step 2: Run** `pio test -e native -f test_face` → Expected: FAIL (headers missing).
- [ ] **Step 3: Implement.** Heart bitmaps `HEART_BIG`/`HEART_SMALL` copied from `clock_controller.py`.
- [ ] **Step 4: Run** → Expected: PASSED. Then `pio test -e native` → all PASSED.
- [ ] **Step 5: Commit** `ESP32: face and tests as a state machine`.

### Task 3: Validation

**Files:**
- Create: `lib/clockcore/src/validate.h`, `validate.cpp`
- Test: `test/test_validate/test_main.cpp`

**Interfaces:**
- Produces:
  ```cpp
  bool cleanText(const std::string &s);        // valid UTF-8, no byte < 32, no 127
  bool validSsid(const std::string &s);        // cleanText, 1..32 bytes
  bool validPassword(const std::string &s);    // cleanText, empty or 8..63 characters (UTF-8 code points)
  bool validBrightness(long v);                // 5..100
  bool validPosixTz(const std::string &s);     // at most 64 chars; POSIX "std offset[dst[offset][,start[/time],end[/time]]]"
  bool hostAllowed(const std::string &hostHeader, const std::string &hostname);
  ```
  `validPosixTz` grammar: name = 3+ letters, or `<` + 1+ of letters/digits/`+`/`-` + `>`; offset = `[+-]h[h][:mm[:ss]]`, hours 0–24; rule = `Mm.w.d` (m 1–12, w 1–5, d 0–6), `Jn` (1–365) or `n` (0–365); time = `[+-]h[hh][:mm[:ss]]`, hours up to 167. `hostAllowed`: as Pi `_host_allowed` (IPv4 literal, `[IPv6]`, `localhost`, hostname, `hostname.local`; case-insensitive; one trailing dot ignored; optional `:port`).

- [ ] **Step 1: Write the failing tests.**
  - `every_zone_on_the_page_is_valid`: the test opens `../../web/timezones.js`, takes the third string of every row with `std::regex`, expects at least 29 distinct values and `validPosixTz` true for each.
  - `bad_zones`: false for `""`, `"not a zone"`, `"CET"`, `"CET-1CEST,M13.1.0,M10.5.0"`, `"CET-1CEST,M3.5.0"`, `"<+03-3"`, `"AB-1"`, a valid zone padded to 65 characters, `"CET-1\n"`.
  - `ssid_password_limits`: SSID `""` false, 32 bytes true, 33 bytes false, `"caf\xc3\xa9"` true, `"a\x01b"` false, `"\xff"` false; password `""` true, 7 chars false, 8 true, 63 true, 64 false.
  - `brightness_limits`: 4 false, 5 true, 100 true, 101 false.
  - `hosts`: with hostname `wordclock-3fa2`: true for `192.168.1.50`, `192.168.1.50:8080`, `localhost:8081`, `WordClock-3FA2.local`, `wordclock-3fa2.local.`, `[fe80::1]:80`; false for `evil.example`, `captive.apple.com`, `""`, `wordclock-3fa2.evil.example`, `999.1.1.1`.
- [ ] **Step 2: Run** `pio test -e native -f test_validate` → Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** → Expected: PASSED.
- [ ] **Step 5: Commit** `ESP32: input validation, POSIX time zone check`.

### Task 4: Settings

**Files:**
- Create: `lib/clockcore/src/settings.h`, `settings.cpp`
- Test: `test/test_settings/test_main.cpp`; add `MemoryStore` to `test/support/fakes.h`

**Interfaces:**
- Consumes: Task 3.
- Produces:
  ```cpp
  struct Store {                                       // flash on the chip, a map in tests
    virtual bool get(const char *key, std::string &value) = 0;   // false if the key is not stored
    virtual bool put(const char *key, const std::string &value) = 0;
    virtual ~Store() {}
  };
  struct Settings { std::string ssid, password, tzName, tzPosix; int brightness; };
  Settings loadSettings(Store &store, const Settings &defaults);  // a stored value that fails its check gives the default
  bool saveWifi(Store &store, const std::string &ssid, const std::string &password);
  bool saveTimezone(Store &store, const std::string &name, const std::string &posix);
  bool saveBrightness(Store &store, int value);
  ```
  Keys: `ssid`, `pass`, `tz_name`, `tz_posix`, `bright` (decimal text). `MemoryStore` has `failWrites` for tests.

- [ ] **Step 1: Write the failing tests.** `empty_store_gives_defaults`; `stored_values_win`; `bad_stored_values_fall_back_per_key` (brightness `"0"` and `"abc"`, 70-character `tz_posix`, 40-byte `ssid`, 5-character `pass` → that key's default, the other keys kept); `zone_name_and_posix_fall_back_together` (invalid `tz_posix` → both `tzName` and `tzPosix` from defaults); `save_then_load_round_trip`; `failed_write_returns_false`.
- [ ] **Step 2: Run** `pio test -e native -f test_settings` → Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** → Expected: PASSED.
- [ ] **Step 5: Commit** `ESP32: settings with per-key validation`.

### Task 5: Wi‑Fi rules

**Files:**
- Create: `lib/clockcore/src/wifi.h`, `wifi.cpp`
- Test: `test/test_wifi/test_main.cpp`; add `FakeRadio` to `test/support/fakes.h`

**Interfaces:**
- Consumes: Task 4.
- Produces:
  ```cpp
  struct Network { std::string ssid; int rssi; bool secure; };
  struct Radio {                                       // loop task only
    virtual void join(const std::string &ssid, const std::string &password) = 0;   // returns at once
    virtual bool connected() = 0;                      // has an address obtained after the last join();
                                                       // false from join() until then, even if the old link lingers
    virtual std::string ssid() = 0;                    // "" when not connected
    virtual std::string ip() = 0;                      // "" when not connected
    virtual int rssi() = 0;
    virtual void startScan() = 0;
    virtual int scanDone(std::vector<Network> &out) = 0;   // 0 running, 1 done (out filled), -1 failed
    virtual ~Radio() {}
  };
  struct WifiStatus { bool connected; std::string ssid, ip; int rssi; };
  enum class WifiPhase { Idle, Connecting, Connected, Failed };
  struct WifiState { WifiPhase phase; std::string ssid, ip; };   // ssid of the last change; "" before any
  class Wifi {                                         // not thread-safe; App locks around it
   public:
    Wifi(Radio &radio, Store &store, Settings &settings);
    void begin(uint32_t nowMs);                        // joins settings.ssid if it is not empty
    void step(uint32_t nowMs);                         // loop task
    bool change(const std::string &ssid, const std::string &password, uint32_t nowMs);  // false = busy
    WifiState state() const;
    WifiStatus status() const;                         // snapshot taken in step()
    bool scan(bool refresh, uint32_t nowMs, std::vector<Network> &out);   // false = scanning
  };
  ```
  Rules: `change` sets `Connecting`; after 1 s `step` calls `radio.join(new)`; connected with the new SSID within 30 s → `saveWifi`, update `settings`, `Connected` with the IP; otherwise `radio.join(previous)` if there was one, wait until connected or 20 s, then `Failed`. `scan`: as Pi `api_scan` + `System.start_scan` (first call starts a scan; a result is fresh for 15 s after it finished; `refresh` restarts a finished one); results strongest first, one entry per SSID (strongest), hidden (empty SSID) dropped; a scan that fails or runs over 20 s ends as an empty list; no scan is started while a change is `Connecting`. `FakeRadio`: scripted networks with passwords, `joinDelayMs`, `scanDelayMs`, `joins` log, and `lingerMs`: for that long after `join()` the raw link still looks up (as the chip's does), which `connected()` must hide.

- [ ] **Step 1: Write the failing tests.**
  - `begin_joins_the_saved_network`; `no_credentials_never_joins` (1000 steps over 10 minutes: `joins.empty()`, phase `Idle`, `status().connected == false`).
  - `good_password_connects_and_saves`: phase `Connecting` right after `change`; no `join` before 1000 ms; `Connected` with ssid and ip; `store` has the new `ssid`/`pass`.
  - `wrong_password_goes_back`: `Failed` at or before 51 000 ms and not before the previous network is back; `joins` is `[old, new, old]`; `store` and `settings` still hold the old network.
  - `wrong_password_for_the_network_it_is_already_on`: `FakeRadio.lingerMs = 500`; change to the current SSID with a wrong password → never `Connected`, `Failed` within 51 000 ms, the stored password is still the old one, and the clock is back on the network with it.
  - `wrong_password_with_no_previous_network`: `Failed` at 31 000 ms, `joins` is `[new]`.
  - `second_change_while_connecting_is_refused`: returns false; first change unaffected.
  - `change_allowed_again_after_failed_or_connected`.
  - `open_network_joins_with_empty_password`.
  - `state_keeps_the_last_result` (still `Failed` an hour later).
  - `first_scan_starts_and_reports_scanning`, `scan_result_is_sorted_deduped_without_hidden`, `fresh_result_is_reused_for_15_s`, `refresh_restarts_a_finished_scan`, `scan_slower_than_15_s_is_still_delivered`, `failed_scan_gives_empty_list_and_can_run_again`, `scan_over_20_s_gives_empty_list`, `no_scan_starts_during_a_change`.
  - `works_across_millis_wrap`: start at `0xFFFFF000`, a change succeeds.
- [ ] **Step 2: Run** `pio test -e native -f test_wifi` → Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** → Expected: PASSED.
- [ ] **Step 5: Commit** `ESP32: Wi‑Fi change with a way back, scan cache`.

### Task 6: The app and the API

**Files:**
- Create: `lib/clockcore/src/app.h`, `app.cpp`, `api.h`, `api.cpp`
- Test: `test/test_app/test_main.cpp`, `test/test_api/test_main.cpp`; add `FakePlatform` to `fakes.h`

**Interfaces:**
- Consumes: Tasks 1–5.
- Produces:
  ```cpp
  struct Platform {
    virtual bool localTime(int &hour24, int &minute) = 0;   // false until the time is known
    virtual void applyTimezone(const std::string &posix) = 0;
    virtual ~Platform() {}
  };
  struct Status { WifiStatus wifi; std::string tzName, tzPosix; int brightness; uint32_t uptimeSeconds;
                  std::string time;                          // "HH:MM", "00:00" until the time is known
                  std::vector<FaceWord> face; Test test; };
  class App {
   public:
    App(Display &d, Radio &r, Store &s, Platform &p, GifSource *gif, const Settings &defaults, ColorPicker pick);
    void begin(uint32_t nowMs);          // loads settings, applies zone and brightness, starts Wi‑Fi
    void loopStep(uint32_t nowMs);       // loop task: brightness, test or time, hourly animation, Wi‑Fi
    Status status(uint32_t nowMs);
    bool setBrightness(long value);      // false = bad value
    bool setTimezone(const std::string &name, const std::string &posix);   // false = bad zone
    bool runTest(const std::string &name);   // leds|words|gif|resume; false = unknown
    bool changeWifi(const std::string &ssid, const std::string &password, uint32_t nowMs);   // false = busy
    WifiState wifiState();
    bool scan(bool refresh, uint32_t nowMs, std::vector<Network> &out);
  };
  struct Asset { const char *path, *contentType; const uint8_t *data; size_t length; };   // gzip bytes
  struct Info { std::string board, hostname, apSsid, version; };
  struct Request { std::string method, path, query, host, contentType, body, localAddress;   // "192.168.1.50" or "127.0.0.1:8081"
                   bool chunked = false; bool bodyComplete = true;
                   long contentLength = 0; };              // -1: the header is not a non-negative number
  struct Response { int status = 200; std::string contentType, body, location; const Asset *asset = nullptr; };
  class Api {
   public:
    Api(App &app, Info info, const Asset *assets, size_t assetCount);
    Response handle(const Request &req, uint32_t nowMs);
  };
  ```
  `App::loopStep`: face redraw at most once a second and at once after a brightness, zone or test change; a brightness change redraws with `force`; the hourly animation (minute 0, new hour, GIF available) plays through `TestRunner` for 4 s while `status().test` stays `None`; before the time is known the face is blank. `Api::handle`: order of checks and routes as Pi `_dispatch` and `ROUTES`; `HEAD` handled as `GET`; `/api/info` reports `platform: "esp32"`, `capabilities: ["wifi","timezone","brightness","tests"]`, `mode: "normal"`; `/` serves the asset `/index.html`; an unknown page path is `404` `text/plain` `Not found`; redirect target `http://<localAddress>/`.

- [ ] **Step 1: Write the failing `test_app` tests.** `status_shape_and_defaults`; `face_is_blank_until_time_is_known` (`face` empty, `time == "00:00"`, all pixels 0); `brightness_applies_saves_and_redraws`; `brightness_out_of_range_changes_nothing`; `timezone_applies_and_saves` (`FakePlatform.applied` holds the posix); `bad_timezone_keeps_settings`; `test_then_time_comes_back`; `new_test_replaces_running_one`; `resume_with_nothing_running`; `unknown_test`; `hourly_animation_plays_once_per_hour_and_status_test_stays_null`; `stored_settings_are_used_at_begin`.
- [ ] **Step 2: Write the failing `test_api` tests.** One per row of the spec's error table that the Pi tests cover, plus the happy paths. Port the cases of `raspberry-pi/tests/test_web_server.py` that apply: `info`, `status` (JSON shape as the contract test checks it, colours as lowercase `#rrggbb`, `wifi.ssid`/`ip` `null` when not connected), `brightness` (ok, 0, 101, `"50"`, `50.5`, `true`, missing), `bad_json` (not JSON, a JSON array, `contentLength = -1`, `bodyComplete = false`), `too_large` (4097), `length_required` (`chunked`), `bad_content_type` (`text/plain`; `application/json; charset=utf-8` is accepted), `not_found`, `method_not_allowed` (GET on `/api/brightness`, PUT on anything, POST on `/`), `bad_host` with the message `Open the clock at http://192.168.1.50/`, `host_with_trailing_dot`, `foreign_host_page_redirects` (302, `Location: http://192.168.1.50/`), `wifi` (202, missing ssid, 33-byte ssid, 7-character password, control character, `busy` → 409), `wifi_state`, `scan` (`scanning` then `done` with the list; `?refresh=1`), `timezone` (ok, `Mars/Base` + `not a zone`, 65 characters, missing name), `test` (each name, `disco`), `setup_finish`, `static` (`/`, `/app.js`, `/nope` → 404, `/../etc/passwd` → 404), `head_is_get`.
- [ ] **Step 3: Run** `pio test -e native -f test_app -f test_api` → Expected: FAIL.
- [ ] **Step 4: Implement.**
- [ ] **Step 5: Run** `pio test -e native` → Expected: all PASSED.
- [ ] **Step 6: Commit** `ESP32: app state and the JSON API`.

### Task 7: Page assets and the simulator

**Files:**
- Create: `esp/wordclock/scripts/embed_web.py`, `esp/wordclock/scripts/test_embed_web.py`
- Create: `esp/wordclock/sim/main.cpp`, `esp/wordclock/scripts/test_sim.py`
- Modify: `platformio.ini` (`extra_scripts = pre:scripts/embed_web.py` for the chip envs and `sim`)

**Interfaces:**
- Consumes: Task 6.
- Produces: `src/web_assets.h` (generated, git-ignored): `static const wc::Asset WEB_ASSETS[]`, `WEB_ASSET_COUNT`; `src/version.h`: `#define WC_VERSION "<contents of VERSION>"`. `embed_web.py` exposes `build(web_dir, version_file, out_dir)`; under PlatformIO it calls it with `<repo>/web`, `<repo>/VERSION`, `<project>/src`. Simulator: `.pio/build/sim/program [port]` (default 8081).

- [ ] **Step 1: Write the failing Python tests** (`python3 -m unittest esp/wordclock/scripts/test_embed_web.py`): `every_web_file_is_listed_with_its_type` (`/index.html` `text/html; charset=utf-8`, `.css`, `.js` types as Pi `CONTENT_TYPES`); `bytes_gunzip_to_the_source`; `same_input_gives_same_output` (gzip `mtime=0`); `version_header_matches_VERSION`.
- [ ] **Step 2: Run** → Expected: FAIL (module missing). **Implement `embed_web.py`. Run** → Expected: OK.
- [ ] **Step 3: Write `sim/main.cpp`.** POSIX sockets, one `std::thread` per connection, `Connection: close`; reads the request line, headers and a `Content-Length` body with a 5 s receive timeout (`bodyComplete = false` if it comes short); builds `wc::Request`; writes `wc::Response` (assets with `Content-Encoding: gzip`; every answer with `Cache-Control: no-cache`, redirects `no-store`). A loop thread calls `app.loopStep` every 10 ms. Uses `FakeDisplay`, `MemoryStore`, a `FakeRadio` set up like the Pi's `FakeSystem` (same five networks, already on `Kowalscy-5G` at `192.168.1.42`, join takes 1.5 s, a password containing `wrong` fails), and a `HostPlatform` (`localtime_r`, `setenv("TZ")` + `tzset`). Hostname `wordclock-sim`.
- [ ] **Step 4: Run the contract test against it.** `pio run -e sim && (.pio/build/sim/program 8081 & echo $! > /tmp/sim.pid; sleep 1; python3 ../../tools/api_contract_test.py http://localhost:8081 --write; kill $(cat /tmp/sim.pid))` → Expected: `All checks passed.`
- [ ] **Step 5: Two requests at once.** In `scripts/test_sim.py` (unittest; with `CLOCK_URL` set it tests that clock instead of starting the simulator, otherwise it is skipped if the binary is missing): open a POST to `/api/brightness` that sends half its body, wait 300 ms while 20 `GET /api/status` calls run, send the rest → `200 {"ok": true}` and the brightness is the value sent. Run → Expected: OK.
- [ ] **Step 6: The page on the simulator.** Open `http://localhost:8081/` in headless Chrome: no console errors, the face shows the time, brightness and time zone save, the words test starts and ends, a Wi‑Fi change with `wrong-password` shows the error and with a good password succeeds.
- [ ] **Step 7: Commit** `ESP32: embedded page, simulator that passes the contract test`.

### Task 8: The chip adapters

**Files:**
- Create: `src/defaults.h`, `src/EspDisplay.h/.cpp`, `src/EspRadio.h/.cpp`, `src/NvsStore.h/.cpp`, `src/EspPlatform.h/.cpp`, `src/HttpServer.h/.cpp`
- Modify: `src/GifPlayer.h/.cpp`, `src/main.cpp`, `src/config.h.example`, `src/SerialHelper.cpp` (115200)
- Delete: `src/ClockDisplayHAL.*`, `src/WordClock.*`, `src/NetworkManager.*`

**Interfaces:**
- Consumes: everything above.
- Produces: the firmware. No later task depends on these names.

- [ ] **Step 1: `defaults.h`.** `#if __has_include("config.h")` include it. Two compile errors, each with the fix in its message: `GMT_OFFSET_SEC` defined (an old `config.h`: "replace GMT_OFFSET_SEC/DAYLIGHT_OFFSET_SEC with TIMEZONE and TIMEZONE_NAME, see config.h.example"), and exactly one of `TIMEZONE`/`TIMEZONE_NAME` defined ("define both"). Without the first an existing clock would silently move to Warsaw time; without the second the page shows no city and the contract test cannot restore the zone. Then defaults for anything still undefined: `WIFI_SSID ""`, `WIFI_PASSWORD ""`, `TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"` with `TIMEZONE_NAME "Europe/Warsaw"`, `USE_SERIAL 1`, `LED_PIN` (4 when `CONFIG_IDF_TARGET_ESP32C3`, else 13), `WC_BOARD` (`"ESP32"`, `"ESP32-S3"`, `"ESP32-C3"` from `CONFIG_IDF_TARGET_*`). `config.h.example` gains `TIMEZONE_NAME` and a line saying the file is optional and only gives the values a clock starts with.
- [ ] **Step 2: Adapters.**
  - `EspDisplay : wc::Display` over `Adafruit_NeoPixel(132, LED_PIN, NEO_GRB + NEO_KHZ800)`; `setBrightness(p)` → `pixels.setBrightness(p * 255 / 100)`.
  - `EspRadio : wc::Radio`: `WiFi.mode(WIFI_STA)`, `WiFi.setHostname`, `WiFi.setAutoReconnect(true)`; `join` = `WiFi.disconnect()` + `WiFi.begin` and clears a `gotIp` flag that only the `ARDUINO_EVENT_WIFI_STA_GOT_IP` event sets (`WiFi.status()` keeps reading connected for a moment after `disconnect()`); `connected()` = `gotIp && WiFi.status() == WL_CONNECTED`, and the flag is also cleared on `ARDUINO_EVENT_WIFI_STA_DISCONNECTED`; scan with `WiFi.scanNetworks(true)` / `WiFi.scanComplete()` / `WiFi.scanDelete()`; `secure` = `encryptionType != WIFI_AUTH_OPEN`.
  - `NvsStore : wc::Store` over `Preferences`, namespace `wordclock`.
  - `EspPlatform : wc::Platform`: `localTime` uses `time()` + `localtime_r` and returns false while `tm_year < 2024 - 1900` (never `getLocalTime`, which waits up to 5 s); `applyTimezone` = `setenv("TZ", posix, 1); tzset();`. Time sync is started once in `setup()` with `configTzTime("UTC0", "pool.ntp.org")` **before** `app.begin()`: `configTzTime` sets the zone itself, so `app.begin()` must run after it to put the stored zone back.
  - `GifPlayer : wc::GifSource`: `drawFrame` = `gif.playFrame(false, &delayMs)` drawing through `wc::ledIndex`, `restart` = `gif.reset()`; `download()` reads the body with `readBytes` and accepts it only if all `Content-Length` bytes arrived; `main.cpp` calls it when Wi‑Fi is up and no GIF is loaded, at most once a minute.
  - `HttpServer`: one `server.onRequestBody` and one `server.onNotFound` (no other routes). The body handler keeps each request's body in a buffer it `malloc`s into `request->_tempObject` (length prefix + bytes; only when not chunked and `total <= 4096`). `onNotFound` fills `wc::Request` (`method` from `methodToString()`, `host` from `host()`, `localAddress` from `client()->localIP()`, `chunked` from a `Transfer-Encoding` header, `contentLength` from the header text), calls `api.handle(req, millis())` and sends the `wc::Response` (assets with `Content-Encoding: gzip`, `Cache-Control: no-cache`; redirects `Cache-Control: no-store`).
- [ ] **Step 3: `main.cpp`.** Hostname `wordclock-` + last two MAC bytes in lowercase hex, `ap_ssid` `WordClock-` + the same in uppercase; build `Info`, `Settings` defaults (brightness 100), the adapters, `App`, `Api`; `configTzTime` (above), then `app.begin`; `MDNS.begin(hostname)` + `MDNS.addService("http", "tcp", 80)`; `server.begin()`. `loop()`: `app.loopStep(millis()); delay(5);`.
- [ ] **Step 4: Build all chips.** `pio run -e esp32 -e esp32s3 -e esp32c3` → Expected: three `SUCCESS`, each `Flash:` line under 1,572,864 bytes. Then, with `src/config.h` moved away: same command → Expected: three `SUCCESS`.
- [ ] **Step 5: Run** `pio test -e native` → Expected: all PASSED (nothing in the core changed).
- [ ] **Step 6: Commit** `ESP32: web server, flash settings and non-blocking Wi‑Fi on the chip`.

### Task 9: CI and docs

**Files:**
- Create: `.github/workflows/ci.yml`
- Modify: `docs/installation_esp32.md`, `README.md`, the spec's status line

- [ ] **Step 1: `ci.yml`**, on pull requests and pushes to `main` and `develop`. Job `pi`: Python 3.9 and 3.12, `python3 -m unittest discover -s raspberry-pi/tests`. Job `esp32`: install PlatformIO, `python3 -m unittest esp/wordclock/scripts/test_embed_web.py`, `pio test -e native`, `pio run -e esp32 -e esp32s3 -e esp32c3` (no `config.h`), `pio run -e sim`, then the contract test with `--write` and `scripts/test_sim.py` against the simulator.
- [ ] **Step 2: Docs.** `installation_esp32.md`: pick the env for your chip (`esp32`, `esp32s3`, `esp32c3`), `config.h` optional, the clock's page at `http://wordclock-xxxx.local/` (the name is printed on the serial log at 115200), which chips are tested on a real clock, the LED pin per chip, how to run the tests and the simulator. README: one paragraph that the page now works on the ESP32.
- [ ] **Step 3: Verify.** Push the branch; Expected: both CI jobs green on the pull request.
- [ ] **Step 4: Commit** `CI for both clocks; ESP32 docs`.

## Done when (real hardware)

The host tests cover the logic. They do not cover the web server library, real Wi‑Fi, flash storage or the LEDs. Step 3 is done when, on a real ESP32 DevKit clock:

1. `python3 tools/api_contract_test.py http://<clock ip> --write` prints `All checks passed.`, and `CLOCK_URL=http://<clock ip> python3 -m unittest esp/wordclock/scripts/test_sim.py` passes (a status poll in the middle of a POST).
2. The page at `http://wordclock-xxxx.local/` loads on a phone and the face matches the LEDs.
3. Brightness and time zone survive a power cycle: after it, the LEDs show the time in the stored zone, not only the status.
4. A Wi‑Fi change with a wrong password ends with the error on the page and the clock back on the old network within 75 s, both for another network and for the network the clock is already on (after a power cycle it still joins); with the right password the clock moves and keeps the new network after a power cycle.
5. Each test (LEDs, words, animation) runs and the time comes back; the page stays responsive during the hourly animation.
6. Two hours of uptime with the page open: `uptime` keeps counting, no restart in the serial log.
7. Added after the final review: entering the network the clock is already on, with the right password, ends with `connected` (not an error).
8. Added after the final review: with the router switched off for two minutes and on again, the clock is back on the page within a minute of the router being ready, without a power cycle.
9. Added after the final review: a clock whose saved network no longer exists joins the network from `config.h` within about 40 s of starting.

ESP32‑S3 and ESP32‑C3 stay "compiles, not tested on a clock" until the same list passes on one.
