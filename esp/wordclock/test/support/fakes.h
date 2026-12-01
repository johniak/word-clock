// Stand-ins for the chip, used by the native tests and by the simulator.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "app.h"
#include "display.h"
#include "settings.h"
#include "tests.h"
#include "wifi_rules.h"
#include "words.h"

struct FakeDisplay : wc::Display {
  std::vector<uint32_t> pixels = std::vector<uint32_t>(wc::NUM_LEDS, 0);
  int shows = 0;
  int brightness = 0;

  void setPixel(int index, uint32_t rgb) override {
    if (index >= 0 && index < wc::NUM_LEDS) pixels[index] = rgb;
  }
  void fill(uint32_t rgb) override { pixels.assign(wc::NUM_LEDS, rgb); }
  void show() override { shows++; }
  void setBrightness(int percent) override { brightness = percent; }

  int lit() const {
    int n = 0;
    for (uint32_t p : pixels) n += p != 0;
    return n;
  }
};

struct FakeGif : wc::GifSource {
  bool present = true;
  int holdMs = 100;
  int restarts = 0;
  int frames = 0;

  bool available() override { return present; }
  void restart() override { restarts++; }
  int drawFrame(wc::Display &d) override {
    d.fill(0x101010 + frames);
    d.show();
    frames++;
    return holdMs;
  }
};

struct MemoryStore : wc::Store {
  std::map<std::string, std::string> values;
  bool failWrites = false;
  int writes = 0;

  bool get(const char *key, std::string &value) override {
    auto it = values.find(key);
    if (it == values.end()) return false;
    value = it->second;
    return true;
  }
  bool put(const char *key, const std::string &value) override {
    if (failWrites) return false;
    values[key] = value;
    writes++;
    return true;
  }
};

// A radio with scripted networks. Tests move `now` forward themselves.
struct FakeRadio : wc::Radio {
  struct Known {
    std::string ssid, password;
    int rssi;
    bool secure;
  };
  std::vector<Known> networks;
  std::vector<wc::Network> scanResults;  // what a scan returns, raw: may hold duplicates and hidden networks
  uint32_t now = 0;
  uint32_t joinDelayMs = 1500;
  uint32_t lingerMs = 0;  // after join() the old link still looks up for this long, as it does on the chip
  uint32_t scanDelayMs = 2000;
  bool scanFails = false;
  std::vector<std::string> joins;
  int scans = 0;
  // If set, decides which passwords work, instead of the list above
  std::function<bool(const std::string &ssid, const std::string &password)> accepts;

  void join(const std::string &ssid, const std::string &password) override {
    settle();
    joins.push_back(ssid);
    if (linked_) lingerUntil_ = now + lingerMs, lingering_ = true;
    pending_ = true;
    pendingSsid_ = ssid;
    pendingOk_ = false;
    for (const auto &n : networks) pendingOk_ = pendingOk_ || (n.ssid == ssid && n.password == password);
    if (accepts) pendingOk_ = accepts(ssid, password);
    if (failJoins > 0) failJoins--, pendingOk_ = false;
    readyAt_ = now + joinDelayMs;
  }
  bool connected() override {
    settle();
    return linked_;
  }
  uint32_t addressCount() override {
    settle();
    return addresses_;
  }
  std::string ssid() override { return connected() ? ssid_ : ""; }
  std::string ip() override { return connected() ? "192.168.1." + std::to_string(40 + addresses_) : ""; }
  int rssi() override {
    for (const auto &n : networks)
      if (n.ssid == ssid_) return n.rssi;
    return 0;
  }
  void drop() {  // the link is lost, as when the router restarts; nothing brings it back but a join
    settle();
    linked_ = lingering_ = pending_ = false;
  }
  // The setup network
  bool apOpen = false;
  std::string apSsid;
  int apClients = 0;  // devices on it, while it is open
  int stopJoins = 0;
  int failJoins = 0;  // this many of the next joins fail whatever the password, as a missed handshake does
  void openAccessPoint(const std::string &name) override {
    apOpen = true;
    apSsid = name;
  }
  void closeAccessPoint() override { apOpen = false; }
  int accessPointClients() override { return apOpen ? apClients : 0; }
  void stopJoining() override {
    settle();
    stopJoins++;
    linked_ = lingering_ = pending_ = false;
  }
  void startScan() override {
    scans++;
    scanning_ = true;
    scanStarted_ = now;
  }
  int scanDone(std::vector<wc::Network> &out) override {
    if (!scanning_) return -1;
    if (uint32_t(now - scanStarted_) < scanDelayMs) return 0;
    scanning_ = false;
    if (scanFails) return -1;
    out = scanResults;
    return 1;
  }

 private:
  void settle() {
    if (lingering_ && int32_t(now - lingerUntil_) >= 0) lingering_ = false, linked_ = false;
    if (pending_ && int32_t(now - readyAt_) >= 0) {
      pending_ = false;
      lingering_ = false;
      linked_ = pendingOk_;
      if (pendingOk_) ssid_ = pendingSsid_, addresses_++;
    }
  }
  bool linked_ = false, lingering_ = false, pending_ = false, pendingOk_ = false, scanning_ = false;
  std::string ssid_, pendingSsid_;
  uint32_t lingerUntil_ = 0, readyAt_ = 0, scanStarted_ = 0, addresses_ = 0;
};

struct FakePlatform : wc::Platform {
  bool known = true;  // false: the clock has not synced its time yet
  int hour = 13, minute = 5;
  std::vector<std::string> applied;  // every zone applied, in order

  bool localTime(int &hour24, int &min) override {
    hour24 = hour;
    min = minute;
    return known;
  }
  void applyTimezone(const std::string &posix) override { applied.push_back(posix); }
};

// A whole clock on fakes: on "Home" (unless given other defaults), 13:05, GIF loaded.
struct ClockRig {
  FakeDisplay display;
  FakeRadio radio;
  MemoryStore store;
  FakePlatform platform;
  FakeGif gif;
  static wc::Settings home() { return {"Home", "homepass1", "Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3", 100}; }
  static wc::Settings noNetwork() { return {"", "", "Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3", 100}; }
  wc::Settings defaults;
  int picks = 0;
  wc::App app{display, radio, store, platform, &gif, defaults, [this] { return wc::COLORS[picks++ % wc::COLOR_COUNT]; }};
  uint32_t now = 0;

  explicit ClockRig(uint32_t start = 0, const wc::Settings &d = home()) : defaults(d), now(start) {
    radio.networks = {{"Home", "homepass1", -50, true}, {"Cafe", "kawa12345", -60, true}, {"Free", "", -70, false}};
    radio.scanResults = {{"Home", -50, true}, {"Cafe", -60, true}, {"Free", -70, false}};
    radio.now = now;
  }
  void run(uint32_t ms, uint32_t stepMs = 10) {
    for (uint32_t end = now + ms; int32_t(end - now) > 0;) {
      now += stepMs;
      radio.now = now;
      app.loopStep(now);
    }
  }
  void start() {  // boot and get online
    app.begin(now);
    run(3000, 100);
  }
};
