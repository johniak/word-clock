// The clock as a whole: the settings, the face, the tests and the Wi-Fi, behind one lock.
// The web server calls it from its own task; loopStep() runs on the loop task and is the only
// place that touches the LEDs and the radio.
#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "display.h"
#include "face.h"
#include "settings.h"
#include "tests.h"
#include "wifi_rules.h"

namespace wc {

struct Platform {
  virtual bool localTime(int &hour24, int &minute) = 0;  // false until the time is known
  virtual void applyTimezone(const std::string &posix) = 0;
  virtual ~Platform() {}
};

struct Status {
  WifiStatus wifi;
  std::string tzName, tzPosix;
  int brightness;
  uint32_t uptimeSeconds;
  std::string time;            // "HH:MM"; "00:00" until the time is known
  std::vector<FaceWord> face;  // the time as the LEDs show it; stays the same while a test runs
  Test test;                   // a test started from the page; the hourly animation is not one
};

class App {
 public:
  App(Display &display, Radio &radio, Store &store, Platform &platform, GifSource *gif, const Settings &defaults,
      ColorPicker pick);

  void setupNetworkName(const std::string &ssid);  // the clock's own setup network; before begin()
  void begin(uint32_t nowMs);     // loop task, once: loads the settings and starts Wi-Fi
  void loopStep(uint32_t nowMs);  // loop task, every few milliseconds

  // From here on: any task.
  Status status(uint32_t nowMs);
  bool setBrightness(long value);                                         // false: not 5..100
  bool setTimezone(const std::string &name, const std::string &posix);    // false: not a usable zone
  bool runTest(const std::string &name);                                  // leds, words, gif or resume
  bool changeWifi(const std::string &ssid, const std::string &password, uint32_t nowMs);  // false: busy
  WifiState wifiState();
  bool setupMode();                     // the clock's own setup network is open
  void finishSetup(uint32_t nowMs);     // closes it shortly, if the clock is on a network by then
  void forgetWifi(uint32_t nowMs);      // BOOT held: forget the saved network and open the setup network
  bool scan(bool refresh, uint32_t nowMs, std::vector<Network> &out);     // false: still scanning

 private:
  std::mutex mutex_;
  Display &display_;
  Store &store_;
  Platform &platform_;
  GifSource *gif_;
  Settings defaults_;
  Settings settings_;
  Face face_;
  TestRunner tests_;
  Wifi wifi_;

  // Left by the web task for the loop task
  int pendingBrightness_ = -1;
  Test pendingTest_ = Test::None;
  bool pendingStop_ = false;

  Test shownTest_ = Test::None;  // what status reports
  bool hourly_ = false;          // the runner is playing the hourly animation
  int lastHour_ = -1;
  bool timeKnown_ = false;
  int hour_ = 0, minute_ = 0;
  uint32_t lastStepMs_ = 0;
  uint64_t uptimeMs_ = 0;
};

}  // namespace wc
