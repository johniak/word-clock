#include <unity.h>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>

#include "validate.h"

using namespace wc;

void setUp() {}
void tearDown() {}

// Tests run from esp/wordclock; the page's zone list is two folders up.
void test_every_zone_on_the_page_is_valid() {
  std::ifstream file("../../web/timezones.js");
  TEST_ASSERT_TRUE_MESSAGE(file.good(), "cannot open ../../web/timezones.js");
  std::stringstream text;
  text << file.rdbuf();
  std::string js = text.str();
  std::regex row("\\[\"[^\"]*\",\\s*\"[^\"]*\",\\s*\"([^\"]*)\"\\]");
  std::set<std::string> zones;
  for (std::sregex_iterator it(js.begin(), js.end(), row), end; it != end; ++it) zones.insert((*it)[1]);
  TEST_ASSERT_GREATER_OR_EQUAL(29, zones.size());
  for (const auto &zone : zones) TEST_ASSERT_TRUE_MESSAGE(validPosixTz(zone), zone.c_str());
}

void test_other_real_zones() {
  for (const char *zone : {"<-03>3<-02>,M3.5.0/-2,M10.5.0/-1", "NST3:30NDT,M3.2.0,M11.1.0", "<+1030>-10:30<+11>-11,M10.1.0,M4.1.0",
                           "IST-2IDT,M3.4.4/26,M10.5.0", "CST6CDT,J60,J300", "EST5EDT,59,300/2", "UTC0", "EST+5"})
    TEST_ASSERT_TRUE_MESSAGE(validPosixTz(zone), zone);
}

void test_bad_zones() {
  std::string tooLong = "CET-1CEST,M3.5.0,M10.5.0/3";
  while (tooLong.size() < 65) tooLong = "A" + tooLong;
  for (const std::string &zone : std::initializer_list<std::string>{
           "", "not a zone", "CET", "CET-1CEST,M13.1.0,M10.5.0", "CET-1CEST,M3.5.0", "<+03-3", "AB-1", tooLong,
           "CET-1\n", "CET-1CEST,M3.6.0,M10.5.0", "CET-1CEST,M3.5.7,M10.5.0", "CET-25", "CET-1:60",
           "CET-1CEST,M3.5.0,M10.5.0/168", "CET-1CEST,M3.5.0,M10.5.0,", "CET-1 ", "<>3", "CET-1,M3.5.0,M10.5.0",
           "CET-1CEST,J0,J300", "CET-1CEST,J1,366", "Europe/Warsaw"})
    TEST_ASSERT_FALSE_MESSAGE(validPosixTz(zone), zone.c_str());
}

void test_ssid_password_limits() {
  TEST_ASSERT_FALSE(validSsid(""));
  TEST_ASSERT_TRUE(validSsid(std::string(32, 'a')));
  TEST_ASSERT_FALSE(validSsid(std::string(33, 'a')));
  TEST_ASSERT_TRUE(validSsid("caf\xc3\xa9"));
  TEST_ASSERT_TRUE(validSsid("Dom \xf0\x9f\x8f\xa0"));  // emoji, 4-byte UTF-8
  TEST_ASSERT_FALSE(validSsid(std::string("a\x01" "b")));
  TEST_ASSERT_FALSE(validSsid("a\x7f"));
  TEST_ASSERT_FALSE(validSsid("\xff"));
  TEST_ASSERT_FALSE(validSsid("\xc3"));               // cut-off sequence
  TEST_ASSERT_FALSE(validSsid("\xc0\xaf"));           // overlong
  TEST_ASSERT_FALSE(validSsid("\xed\xa0\x80"));       // lone surrogate
  TEST_ASSERT_FALSE(validSsid(std::string("a\0b", 3)));

  TEST_ASSERT_TRUE(validPassword(""));
  TEST_ASSERT_FALSE(validPassword("1234567"));
  TEST_ASSERT_TRUE(validPassword("12345678"));
  TEST_ASSERT_TRUE(validPassword(std::string(63, 'x')));
  TEST_ASSERT_FALSE(validPassword(std::string(64, 'x')));
  TEST_ASSERT_TRUE(validPassword("\xc5\xbc\xc3\xb3\xc5\x82w123456"));  // 10 characters, 13 bytes
  TEST_ASSERT_FALSE(validPassword("\xc5\xbc\xc3\xb3\xc5\x82w123"));    // 7 characters, 10 bytes
  TEST_ASSERT_FALSE(validPassword("12345678\n"));
}

void test_brightness_limits() {
  TEST_ASSERT_FALSE(validBrightness(4));
  TEST_ASSERT_TRUE(validBrightness(5));
  TEST_ASSERT_TRUE(validBrightness(100));
  TEST_ASSERT_FALSE(validBrightness(101));
  TEST_ASSERT_FALSE(validBrightness(-50));
}

void test_hosts() {
  const std::string name = "wordclock-3fa2";
  for (const char *host : {"192.168.1.50", "192.168.1.50:8080", "localhost:8081", "localhost", "WordClock-3FA2.local",
                           "wordclock-3fa2.local.", "wordclock-3fa2", "wordclock-3fa2:80", "[fe80::1]:80", "[::1]", " 10.0.0.1 "})
    TEST_ASSERT_TRUE_MESSAGE(hostAllowed(host, name), host);
  for (const char *host : {"evil.example", "captive.apple.com", "", "wordclock-3fa2.evil.example", "999.1.1.1", "1.2.3",
                           "1.2.3.4.5", "192.168.1.50.evil.example", "[fe80::1", "[]", "[evil.example]", "localhost.evil.example",
                           ".local", "01.2.3.4x"})
    TEST_ASSERT_FALSE_MESSAGE(hostAllowed(host, name), host);
  TEST_ASSERT_FALSE(hostAllowed("", ""));
  TEST_ASSERT_FALSE(hostAllowed(".local", ""));  // a clock without a name answers to no name
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_zone_on_the_page_is_valid);
  RUN_TEST(test_other_real_zones);
  RUN_TEST(test_bad_zones);
  RUN_TEST(test_ssid_password_limits);
  RUN_TEST(test_brightness_limits);
  RUN_TEST(test_hosts);
  return UNITY_END();
}
