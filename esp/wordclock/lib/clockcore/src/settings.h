// The settings the web page changes, and where they are kept.
#pragma once
#include <string>

namespace wc {

struct Store {  // flash on the chip, a map in the tests
  virtual bool get(const char *key, std::string &value) = 0;  // false if nothing is stored under the key
  virtual bool put(const char *key, const std::string &value) = 0;
  virtual ~Store() {}
};

struct Settings {
  std::string ssid, password;   // ssid "" = no network known
  std::string tzName, tzPosix;  // "Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3"
  int brightness;               // 5..100
};

// Stored values win over the defaults. A stored value that fails its check gives the default instead,
// so nothing odd in flash can stop the clock from starting.
Settings loadSettings(Store &store, const Settings &defaults);

// Each is a single write: a network is stored together with its password, a zone name with its rules.
// A power cut in the middle cannot leave half of a pair behind.
bool saveWifi(Store &store, const std::string &ssid, const std::string &password);
bool saveTimezone(Store &store, const std::string &name, const std::string &posix);
bool saveBrightness(Store &store, int value);

}  // namespace wc
