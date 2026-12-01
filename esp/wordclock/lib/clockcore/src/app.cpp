#include "app.h"

#include <cstdio>

#include "validate.h"

namespace wc {

App::App(Display &display, Radio &radio, Store &store, Platform &platform, GifSource *gif, const Settings &defaults,
         ColorPicker pick)
    : display_(display),
      store_(store),
      platform_(platform),
      gif_(gif),
      defaults_(defaults),
      settings_(defaults),
      face_(display, pick),
      tests_(display, pick, gif),
      wifi_(radio, store, settings_) {}

void App::begin(uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(mutex_);
  settings_ = loadSettings(store_, defaults_);
  platform_.applyTimezone(settings_.tzPosix);
  display_.setBrightness(settings_.brightness);
  lastStepMs_ = nowMs;
  wifi_.fallback(defaults_.ssid, defaults_.password);
  wifi_.begin(nowMs);
}

void App::loopStep(uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(mutex_);
  uptimeMs_ += uint32_t(nowMs - lastStepMs_);
  lastStepMs_ = nowMs;

  wifi_.step(nowMs);
  timeKnown_ = platform_.localTime(hour_, minute_);

  bool redraw = false;
  if (pendingBrightness_ >= 0) {
    display_.setBrightness(pendingBrightness_);
    pendingBrightness_ = -1;
    redraw = true;
  }
  if (pendingStop_) {
    pendingStop_ = false;
    hourly_ = false;
    tests_.stop();
  }
  if (pendingTest_ != Test::None) {
    hourly_ = false;
    tests_.start(pendingTest_, nowMs);
    pendingTest_ = Test::None;
  }

  // The hourly animation: once, when a new hour starts, unless a test from the page is running
  if (timeKnown_ && minute_ == 0 && hour_ != lastHour_) {
    lastHour_ = hour_;
    if (tests_.current() == Test::None && gif_ && gif_->available()) {
      hourly_ = true;
      tests_.start(Test::Gif, nowMs);
    }
  }

  if (!tests_.step(nowMs)) {  // a test has just ended or was stopped: its last frame is still on the LEDs
    hourly_ = false;
    shownTest_ = Test::None;
    redraw = true;
  }
  if (tests_.current() != Test::None) return;

  if (timeKnown_) {
    face_.show(hour_, minute_, redraw);
  } else {
    face_.blank();
    if (redraw) {
      display_.fill(0);
      display_.show();
    }
  }
}

Status App::status(uint32_t) {
  std::lock_guard<std::mutex> lock(mutex_);
  Status s;
  s.wifi = wifi_.status();
  s.tzName = settings_.tzName;
  s.tzPosix = settings_.tzPosix;
  s.brightness = settings_.brightness;
  s.uptimeSeconds = uint32_t(uptimeMs_ / 1000);
  char text[8];
  std::snprintf(text, sizeof text, "%02d:%02d", timeKnown_ ? hour_ % 24 : 0, timeKnown_ ? minute_ % 60 : 0);
  s.time = text;
  s.face = face_.words();
  s.test = shownTest_;
  return s;
}

bool App::setBrightness(long value) {
  if (!validBrightness(value)) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  saveBrightness(store_, int(value));  // if flash refuses, the clock still dims until the next restart
  settings_.brightness = int(value);
  pendingBrightness_ = int(value);
  return true;
}

bool App::setTimezone(const std::string &name, const std::string &posix) {
  if (name.empty() || name.size() > POSIX_TZ_MAX || !cleanText(name) || !validPosixTz(posix)) return false;
  std::lock_guard<std::mutex> lock(mutex_);
  saveTimezone(store_, name, posix);
  settings_.tzName = name;
  settings_.tzPosix = posix;
  // Applied here and not in the loop, so the status the page asks for next already has the new time.
  // The lock keeps the loop task from reading the time while the zone changes.
  platform_.applyTimezone(posix);
  timeKnown_ = platform_.localTime(hour_, minute_);
  return true;
}

bool App::runTest(const std::string &name) {
  Test test = name == "leds" ? Test::Leds : name == "words" ? Test::Words : name == "gif" ? Test::Gif : Test::None;
  if (test == Test::None && name != "resume") return false;
  std::lock_guard<std::mutex> lock(mutex_);
  shownTest_ = test;
  pendingTest_ = test;
  pendingStop_ = test == Test::None;
  return true;
}

bool App::changeWifi(const std::string &ssid, const std::string &password, uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(mutex_);
  return wifi_.change(ssid, password, nowMs);
}

WifiState App::wifiState() {
  std::lock_guard<std::mutex> lock(mutex_);
  return wifi_.state();
}

bool App::scan(bool refresh, uint32_t nowMs, std::vector<Network> &out) {
  std::lock_guard<std::mutex> lock(mutex_);
  return wifi_.scan(refresh, nowMs, out);
}

void App::setupNetworkName(const std::string &ssid) {
  std::lock_guard<std::mutex> lock(mutex_);
  wifi_.accessPoint(ssid);
}

bool App::setupMode() {
  std::lock_guard<std::mutex> lock(mutex_);
  return wifi_.setupMode();
}

void App::finishSetup(uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(mutex_);
  wifi_.finishSetup(nowMs);
}

void App::forgetWifi(uint32_t nowMs) {
  std::lock_guard<std::mutex> lock(mutex_);
  wifi_.forget(nowMs);
}

}  // namespace wc
