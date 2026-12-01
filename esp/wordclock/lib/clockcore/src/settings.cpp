#include "settings.h"

#include "validate.h"

namespace wc {

namespace {

const char *const KEY_WIFI = "wifi";      // "<ssid>\n<password>"
const char *const KEY_ZONE = "tz";        // "<name>\n<posix>"
const char *const KEY_BRIGHT = "bright";  // "5".."100"

// Splits "first\nsecond". Neither half can hold a line break itself: text with control characters is refused.
bool splitPair(const std::string &stored, std::string &first, std::string &second) {
  size_t at = stored.find('\n');
  if (at == std::string::npos) return false;
  first = stored.substr(0, at);
  second = stored.substr(at + 1);
  return true;
}

bool validZoneName(const std::string &name) { return !name.empty() && name.size() <= POSIX_TZ_MAX && cleanText(name); }

}  // namespace

Settings loadSettings(Store &store, const Settings &defaults) {
  Settings s = defaults;
  std::string stored, first, second;

  if (store.get(KEY_WIFI, stored) && splitPair(stored, first, second) && validSsid(first) && validPassword(second)) {
    s.ssid = first;
    s.password = second;
  }
  if (store.get(KEY_ZONE, stored) && splitPair(stored, first, second) && validZoneName(first) && validPosixTz(second)) {
    s.tzName = first;
    s.tzPosix = second;
  }
  if (store.get(KEY_BRIGHT, stored) && !stored.empty() && stored.size() <= 3 &&
      stored.find_first_not_of("0123456789") == std::string::npos) {
    int value = std::stoi(stored);
    if (validBrightness(value)) s.brightness = value;
  }
  return s;
}

bool saveWifi(Store &store, const std::string &ssid, const std::string &password) {
  return store.put(KEY_WIFI, ssid + "\n" + password);
}

bool saveTimezone(Store &store, const std::string &name, const std::string &posix) {
  return store.put(KEY_ZONE, name + "\n" + posix);
}

bool saveBrightness(Store &store, int value) { return store.put(KEY_BRIGHT, std::to_string(value)); }

}  // namespace wc
