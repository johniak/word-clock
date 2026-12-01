#include "validate.h"

#include <cctype>

namespace wc {

namespace {

// Length in bytes of the UTF-8 character starting at s[i], or 0 if it is not valid UTF-8.
int utf8Length(const std::string &s, size_t i) {
  auto byte = [&](size_t k) { return k < s.size() ? (unsigned char)s[k] : 0u; };
  auto cont = [&](size_t k) { return (byte(k) & 0xC0) == 0x80; };
  unsigned c = byte(i);
  if (c < 0x80) return 1;
  if (c >= 0xC2 && c <= 0xDF) return cont(i + 1) ? 2 : 0;
  if (c >= 0xE0 && c <= 0xEF) {
    if (!cont(i + 1) || !cont(i + 2)) return 0;
    if (c == 0xE0 && byte(i + 1) < 0xA0) return 0;   // overlong
    if (c == 0xED && byte(i + 1) >= 0xA0) return 0;  // surrogates
    return 3;
  }
  if (c >= 0xF0 && c <= 0xF4) {
    if (!cont(i + 1) || !cont(i + 2) || !cont(i + 3)) return 0;
    if (c == 0xF0 && byte(i + 1) < 0x90) return 0;   // overlong
    if (c == 0xF4 && byte(i + 1) >= 0x90) return 0;  // above U+10FFFF
    return 4;
  }
  return 0;
}

// Number of characters in clean text, or -1 if the text is not clean.
int cleanLength(const std::string &s) {
  int count = 0;
  for (size_t i = 0; i < s.size(); count++) {
    unsigned char c = s[i];
    if (c < 32 || c == 127) return -1;
    int n = utf8Length(s, i);
    if (n == 0) return -1;
    i += n;
  }
  return count;
}

// ---- POSIX TZ: a small parser over the string ----

struct Cursor {
  const std::string &s;
  size_t i = 0;
  bool done() const { return i >= s.size(); }
  char peek() const { return done() ? '\0' : s[i]; }
  bool take(char c) {
    if (peek() != c) return false;
    i++;
    return true;
  }
  // Up to maxDigits digits; false if there is none or the value is over max.
  bool number(int maxDigits, int min, int max) {
    int value = 0, digits = 0;
    while (digits < maxDigits && std::isdigit((unsigned char)peek())) {
      value = value * 10 + (s[i++] - '0');
      digits++;
    }
    return digits > 0 && value >= min && value <= max;
  }
};

bool zoneName(Cursor &c) {
  if (c.take('<')) {
    int n = 0;
    while (std::isalnum((unsigned char)c.peek()) || c.peek() == '+' || c.peek() == '-') {
      c.i++;
      n++;
    }
    return n > 0 && c.take('>');
  }
  int n = 0;
  while (std::isalpha((unsigned char)c.peek())) {
    c.i++;
    n++;
  }
  return n >= 3;
}

// [+-]h[h[h]][:mm[:ss]]
bool clockTime(Cursor &c, int maxHourDigits, int maxHours) {
  if (!c.take('+')) c.take('-');
  if (!c.number(maxHourDigits, 0, maxHours)) return false;
  for (int part = 0; part < 2 && c.take(':'); part++)
    if (!c.number(2, 0, 59)) return false;
  return true;
}

bool startsOffset(const Cursor &c) { return c.peek() == '+' || c.peek() == '-' || std::isdigit((unsigned char)c.peek()); }

// Mm.w.d, Jn or n, each with an optional /time
bool rule(Cursor &c) {
  if (c.take('M')) {
    if (!c.number(2, 1, 12) || !c.take('.') || !c.number(1, 1, 5) || !c.take('.') || !c.number(1, 0, 6)) return false;
  } else if (c.take('J')) {
    if (!c.number(3, 1, 365)) return false;
  } else if (!c.number(3, 0, 365)) {
    return false;
  }
  return !c.take('/') || clockTime(c, 3, 167);
}

bool ipv4(const std::string &host) {
  int parts = 0;
  size_t i = 0;
  while (true) {
    size_t start = i;
    int value = 0;
    while (i < host.size() && std::isdigit((unsigned char)host[i]) && i - start < 3) value = value * 10 + (host[i++] - '0');
    size_t digits = i - start;
    if (digits == 0 || value > 255 || (digits > 1 && host[start] == '0')) return false;
    parts++;
    if (i == host.size()) return parts == 4;
    if (host[i++] != '.' || parts == 4) return false;
  }
}

// Loose on purpose: an address in this shape cannot be a DNS name, which is all the check is for.
bool ipv6(const std::string &host) {
  int colons = 0;
  for (char ch : host) {
    if (ch == ':') colons++;
    else if (!std::isxdigit((unsigned char)ch) && ch != '.') return false;
  }
  return colons >= 2;
}

}  // namespace

bool cleanText(const std::string &s) { return cleanLength(s) >= 0; }

bool validSsid(const std::string &s) { return cleanText(s) && !s.empty() && s.size() <= SSID_MAX_BYTES; }

bool validPassword(const std::string &s) {
  int n = cleanLength(s);
  return n == 0 || (n >= PASSWORD_MIN && n <= PASSWORD_MAX);
}

bool validBrightness(long value) { return value >= BRIGHTNESS_MIN && value <= BRIGHTNESS_MAX; }

bool validPosixTz(const std::string &s) {
  if (s.empty() || s.size() > POSIX_TZ_MAX) return false;
  Cursor c{s};
  if (!zoneName(c) || !startsOffset(c) || !clockTime(c, 2, 24)) return false;
  if (c.done()) return true;  // no daylight saving time
  if (!zoneName(c)) return false;
  if (startsOffset(c) && !clockTime(c, 2, 24)) return false;
  if (c.done()) return true;  // daylight saving time with the library's default dates
  return c.take(',') && rule(c) && c.take(',') && rule(c) && c.done();
}

bool hostAllowed(const std::string &hostHeader, const std::string &hostname) {
  std::string host;
  for (char ch : hostHeader) host += (char)std::tolower((unsigned char)ch);
  size_t first = host.find_first_not_of(" \t"), last = host.find_last_not_of(" \t");
  if (first == std::string::npos) return false;
  host = host.substr(first, last - first + 1);

  if (host[0] == '[') {  // [IPv6]:port
    size_t close = host.find(']');
    return close != std::string::npos && ipv6(host.substr(1, close - 1));
  }
  size_t colon = host.find(':');
  if (colon != std::string::npos && host.find(':', colon + 1) == std::string::npos) host = host.substr(0, colon);
  while (!host.empty() && host.back() == '.') host.pop_back();
  if (host.empty()) return false;

  std::string name;
  for (char ch : hostname) name += (char)std::tolower((unsigned char)ch);
  if (host == "localhost") return true;
  if (!name.empty() && (host == name || host == name + ".local")) return true;
  return ipv4(host) || ipv6(host);
}

}  // namespace wc
