#include <unity.h>
#include "fakes.h"
#include "settings.h"

using namespace wc;

void setUp() {}
void tearDown() {}

static const Settings DEFAULTS = {"HomeNet", "homepass1", "Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3", 100};

static void expectDefaults(const Settings &s) {
  TEST_ASSERT_EQUAL_STRING("HomeNet", s.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("homepass1", s.password.c_str());
  TEST_ASSERT_EQUAL_STRING("Europe/Warsaw", s.tzName.c_str());
  TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", s.tzPosix.c_str());
  TEST_ASSERT_EQUAL(100, s.brightness);
}

void test_empty_store_gives_defaults() {
  MemoryStore store;
  expectDefaults(loadSettings(store, DEFAULTS));
}

void test_stored_values_win() {
  MemoryStore store;
  store.values = {{"wifi", "Cafe\n"}, {"tz", "Asia/Tokyo\nJST-9"}, {"bright", "40"}};
  Settings s = loadSettings(store, DEFAULTS);
  TEST_ASSERT_EQUAL_STRING("Cafe", s.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("", s.password.c_str());  // an open network: the default password must not leak in
  TEST_ASSERT_EQUAL_STRING("Asia/Tokyo", s.tzName.c_str());
  TEST_ASSERT_EQUAL_STRING("JST-9", s.tzPosix.c_str());
  TEST_ASSERT_EQUAL(40, s.brightness);
}

void test_bad_stored_values_fall_back_per_key() {
  for (const char *bad : {"0", "abc", "", "101", "50x", "5.5", " 50", "99999999999999999999"}) {
    MemoryStore store;
    store.values = {{"bright", bad}, {"tz", "Asia/Tokyo\nJST-9"}};
    Settings s = loadSettings(store, DEFAULTS);
    TEST_ASSERT_EQUAL_MESSAGE(100, s.brightness, bad);
    TEST_ASSERT_EQUAL_STRING("JST-9", s.tzPosix.c_str());  // the other keys are kept
  }
  MemoryStore store;
  store.values = {{"wifi", std::string(40, 'a') + "\n12345678"}, {"bright", "40"}};
  Settings s = loadSettings(store, DEFAULTS);
  TEST_ASSERT_EQUAL_STRING("HomeNet", s.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("homepass1", s.password.c_str());  // a password belongs to its network
  TEST_ASSERT_EQUAL(40, s.brightness);

  // A network and its password are one stored value: a bad half drops both
  for (const char *bad : {"Cafe\n12345", "\n12345678", "Cafe", "", "Cafe\n12345678\nmore", "Ca\tfe\n12345678"}) {
    store.values = {{"wifi", bad}};
    s = loadSettings(store, DEFAULTS);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("HomeNet", s.ssid.c_str(), bad);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("homepass1", s.password.c_str(), bad);
  }
}

void test_zone_name_and_posix_fall_back_together() {
  MemoryStore store;
  for (const std::string &bad : {"Asia/Tokyo\n" + std::string(70, 'A'), std::string("Asia/Tokyo"), std::string("\nJST-9"),
                                 std::string("Asia/Tokyo\nnot a zone"), std::string("Bad\tName\nJST-9"), std::string(""),
                                 std::string(65, 'n') + "\nJST-9"}) {
    store.values = {{"tz", bad}};
    expectDefaults(loadSettings(store, DEFAULTS));
  }
}

void test_save_then_load_round_trip() {
  MemoryStore store;
  TEST_ASSERT_TRUE(saveWifi(store, "Cafe", "kawa12345"));
  TEST_ASSERT_TRUE(saveTimezone(store, "Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0"));
  TEST_ASSERT_TRUE(saveBrightness(store, 37));
  Settings s = loadSettings(store, DEFAULTS);
  TEST_ASSERT_EQUAL_STRING("Cafe", s.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("kawa12345", s.password.c_str());
  TEST_ASSERT_EQUAL_STRING("Europe/Lisbon", s.tzName.c_str());
  TEST_ASSERT_EQUAL_STRING("WET0WEST,M3.5.0/1,M10.5.0", s.tzPosix.c_str());
  TEST_ASSERT_EQUAL(37, s.brightness);
  // One write each: a power cut cannot leave a new network with the old password
  TEST_ASSERT_EQUAL(3, store.writes);
  TEST_ASSERT_TRUE(saveWifi(store, "FreeCafe", ""));
  TEST_ASSERT_EQUAL_STRING("", loadSettings(store, DEFAULTS).password.c_str());
}

void test_failed_write_returns_false() {
  MemoryStore store;
  store.failWrites = true;
  TEST_ASSERT_FALSE(saveWifi(store, "Cafe", "kawa12345"));
  TEST_ASSERT_FALSE(saveTimezone(store, "Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0"));
  TEST_ASSERT_FALSE(saveBrightness(store, 37));
  expectDefaults(loadSettings(store, DEFAULTS));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_empty_store_gives_defaults);
  RUN_TEST(test_stored_values_win);
  RUN_TEST(test_bad_stored_values_fall_back_per_key);
  RUN_TEST(test_zone_name_and_posix_fall_back_together);
  RUN_TEST(test_save_then_load_round_trip);
  RUN_TEST(test_failed_write_returns_false);
  return UNITY_END();
}
