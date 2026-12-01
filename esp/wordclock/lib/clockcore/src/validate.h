// Checks on everything that comes in from the web page or from stored settings.
#pragma once
#include <string>

namespace wc {

constexpr int SSID_MAX_BYTES = 32;
constexpr int PASSWORD_MIN = 8, PASSWORD_MAX = 63;
constexpr int BRIGHTNESS_MIN = 5, BRIGHTNESS_MAX = 100;
constexpr int POSIX_TZ_MAX = 64;

bool cleanText(const std::string &s);      // valid UTF-8 without control characters
bool validSsid(const std::string &s);      // 1..32 bytes
bool validPassword(const std::string &s);  // empty (open network) or 8..63 characters
bool validBrightness(long value);          // 5..100

// A POSIX TZ string the C library can use, such as "CET-1CEST,M3.5.0,M10.5.0/3" or "<+03>-3".
// The library accepts almost anything and silently falls back to UTC, so the check is ours.
bool validPosixTz(const std::string &s);

// True if the Host header names this clock: an IP address, localhost, the hostname or hostname.local.
// Anything else may be another website pointing its own name at the clock (DNS rebinding).
bool hostAllowed(const std::string &hostHeader, const std::string &hostname);

}  // namespace wc
