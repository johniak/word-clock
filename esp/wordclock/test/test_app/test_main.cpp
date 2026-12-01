#include <unity.h>
#include "app.h"
#include "expect.h"
#include "fakes.h"

using namespace wc;

void setUp() {}
void tearDown() {}

static Strings names(const std::vector<FaceWord> &face) {
  Strings out;
  for (const auto &f : face) out.push_back(f.word);
  return out;
}

void test_status_shape_and_defaults() {
  ClockRig r;
  r.start();
  Status s = r.app.status(r.now);
  TEST_ASSERT_TRUE(s.wifi.connected);
  TEST_ASSERT_EQUAL_STRING("Home", s.wifi.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("192.168.1.41", s.wifi.ip.c_str());
  TEST_ASSERT_EQUAL(-50, s.wifi.rssi);
  TEST_ASSERT_EQUAL_STRING("Europe/Warsaw", s.tzName.c_str());
  TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", s.tzPosix.c_str());
  TEST_ASSERT_EQUAL(100, s.brightness);
  TEST_ASSERT_EQUAL(3, s.uptimeSeconds);
  TEST_ASSERT_EQUAL_STRING("13:05", s.time.c_str());
  EXPECT_WORDS("IT IS FIVE MINUTES PAST HOUR_1", names(s.face));
  TEST_ASSERT_EQUAL_HEX32(COLORS[0], s.face[0].rgb);
  TEST_ASSERT_EQUAL(int(Test::None), int(s.test));
  TEST_ASSERT_EQUAL(100, r.display.brightness);
  TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", r.platform.applied.back().c_str());
  TEST_ASSERT_EQUAL(1, r.display.shows);  // drawn once, not on every pass of the loop
}

void test_time_is_zero_padded_and_follows_the_clock() {
  ClockRig r;
  r.platform.hour = 7;
  r.platform.minute = 9;
  r.start();
  TEST_ASSERT_EQUAL_STRING("07:09", r.app.status(r.now).time.c_str());
  r.platform.minute = 10;
  r.run(20);
  TEST_ASSERT_EQUAL_STRING("07:10", r.app.status(r.now).time.c_str());
  EXPECT_WORDS("IT IS TEN MINUTES PAST HOUR_7", names(r.app.status(r.now).face));
  TEST_ASSERT_EQUAL(2, r.display.shows);
}

void test_face_is_blank_until_time_is_known() {
  ClockRig r;
  r.platform.known = false;
  r.start();
  Status s = r.app.status(r.now);
  TEST_ASSERT_TRUE(s.face.empty());
  TEST_ASSERT_EQUAL_STRING("00:00", s.time.c_str());
  TEST_ASSERT_EQUAL(0, r.display.lit());
  r.platform.known = true;  // the first sync arrives
  r.run(20);
  TEST_ASSERT_EQUAL(22, r.display.lit());
  TEST_ASSERT_EQUAL_STRING("13:05", r.app.status(r.now).time.c_str());
}

void test_brightness_applies_saves_and_redraws() {
  ClockRig r;
  r.start();
  auto before = r.app.status(r.now).face;
  int shows = r.display.shows;
  TEST_ASSERT_TRUE(r.app.setBrightness(40));
  TEST_ASSERT_EQUAL(40, r.app.status(r.now).brightness);  // reported at once
  TEST_ASSERT_EQUAL(100, r.display.brightness);           // the LEDs belong to the loop task
  r.run(20);
  TEST_ASSERT_EQUAL(40, r.display.brightness);
  TEST_ASSERT_EQUAL(shows + 1, r.display.shows);
  TEST_ASSERT_EQUAL_STRING("40", r.store.values["bright"].c_str());
  auto after = r.app.status(r.now).face;
  for (size_t i = 0; i < before.size(); i++) TEST_ASSERT_EQUAL_HEX32(before[i].rgb, after[i].rgb);  // same colours
}

void test_brightness_out_of_range_changes_nothing() {
  ClockRig r;
  r.start();
  TEST_ASSERT_FALSE(r.app.setBrightness(4));
  TEST_ASSERT_FALSE(r.app.setBrightness(101));
  r.run(20);
  TEST_ASSERT_EQUAL(100, r.app.status(r.now).brightness);
  TEST_ASSERT_EQUAL(100, r.display.brightness);
  TEST_ASSERT_EQUAL(0, r.store.values.count("bright"));
}

void test_timezone_applies_and_saves() {
  ClockRig r;
  r.start();
  TEST_ASSERT_TRUE(r.app.setTimezone("Asia/Tokyo", "JST-9"));
  TEST_ASSERT_EQUAL_STRING("JST-9", r.platform.applied.back().c_str());
  TEST_ASSERT_EQUAL_STRING("Asia/Tokyo", r.app.status(r.now).tzName.c_str());
  TEST_ASSERT_EQUAL_STRING("JST-9", r.app.status(r.now).tzPosix.c_str());
  TEST_ASSERT_EQUAL_STRING("Asia/Tokyo\nJST-9", r.store.values["tz"].c_str());
  r.platform.hour = 21;  // what the platform reports once the zone is applied
  TEST_ASSERT_EQUAL_STRING("13:05", r.app.status(r.now).time.c_str());
  r.run(20);
  TEST_ASSERT_EQUAL_STRING("21:05", r.app.status(r.now).time.c_str());
  EXPECT_WORDS("IT IS FIVE MINUTES PAST HOUR_9", names(r.app.status(r.now).face));
}

void test_time_is_right_in_the_answer_after_a_zone_change() {
  ClockRig r;
  r.start();
  struct Shifting : FakePlatform {  // the hour depends on the zone, as it does on the chip
    bool localTime(int &h, int &m) override {
      h = !applied.empty() && applied.back() == "JST-9" ? 21 : 13;
      m = 5;
      return true;
    }
  };
  Shifting platform;
  FakeDisplay display;
  FakeRadio radio;
  MemoryStore store;
  App app(display, radio, store, platform, nullptr, r.defaults, [] { return 0xFFFFFFu; });
  app.begin(0);
  app.loopStep(10);
  TEST_ASSERT_EQUAL_STRING("13:05", app.status(10).time.c_str());
  app.setTimezone("Asia/Tokyo", "JST-9");
  TEST_ASSERT_EQUAL_STRING("21:05", app.status(10).time.c_str());  // before the loop has run again
}

void test_bad_timezone_keeps_settings() {
  ClockRig r;
  r.start();
  size_t applied = r.platform.applied.size();
  TEST_ASSERT_FALSE(r.app.setTimezone("Mars/Base", "not a zone"));
  TEST_ASSERT_FALSE(r.app.setTimezone("", "JST-9"));
  TEST_ASSERT_FALSE(r.app.setTimezone("Asia/Tokyo", ""));
  TEST_ASSERT_FALSE(r.app.setTimezone("Bad\nName", "JST-9"));
  TEST_ASSERT_EQUAL(applied, r.platform.applied.size());
  TEST_ASSERT_EQUAL_STRING("Europe/Warsaw", r.app.status(r.now).tzName.c_str());
  TEST_ASSERT_EQUAL(0, r.store.values.count("tz"));
}

void test_test_then_time_comes_back() {
  ClockRig r;
  r.start();
  TEST_ASSERT_TRUE(r.app.runTest("words"));
  TEST_ASSERT_EQUAL(int(Test::Words), int(r.app.status(r.now).test));  // reported at once
  r.run(50);
  TEST_ASSERT_EQUAL(2, r.display.lit());  // "IT"
  EXPECT_WORDS("IT IS FIVE MINUTES PAST HOUR_1", names(r.app.status(r.now).face));  // the face keeps the time
  r.run(24 * 420 + 100);
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
  TEST_ASSERT_EQUAL(22, r.display.lit());
  TEST_ASSERT_EQUAL_HEX32(COLORS[0], r.display.pixels[131]);  // "IT" in the colour it had before
}

void test_new_test_replaces_running_one() {
  ClockRig r;
  r.start();
  r.app.runTest("leds");
  r.run(500);
  r.app.runTest("words");
  TEST_ASSERT_EQUAL(int(Test::Words), int(r.app.status(r.now).test));
  r.run(50);
  TEST_ASSERT_EQUAL(2, r.display.lit());
  r.app.runTest("resume");
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
  r.run(20);
  TEST_ASSERT_EQUAL(22, r.display.lit());
}

void test_resume_with_nothing_running() {
  ClockRig r;
  r.start();
  int shows = r.display.shows;
  TEST_ASSERT_TRUE(r.app.runTest("resume"));
  r.run(50);
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
  TEST_ASSERT_EQUAL(22, r.display.lit());
  TEST_ASSERT_LESS_OR_EQUAL(shows + 1, r.display.shows);
}

void test_unknown_test() {
  ClockRig r;
  r.start();
  TEST_ASSERT_FALSE(r.app.runTest("disco"));
  TEST_ASSERT_FALSE(r.app.runTest(""));
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
}

void test_a_test_that_ends_before_the_time_is_known_clears_the_leds() {
  ClockRig r;
  r.platform.known = false;
  r.start();
  r.app.runTest("leds");
  r.run(16 * 132 + 4 * 550 + 100);
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
  TEST_ASSERT_EQUAL(0, r.display.lit());  // not the last white fill
}

void test_hourly_animation_plays_once_per_hour_and_status_test_stays_null() {
  ClockRig r;
  r.platform.hour = 12;
  r.platform.minute = 59;
  r.start();
  TEST_ASSERT_EQUAL(0, r.gif.frames);
  r.platform.hour = 13;
  r.platform.minute = 0;
  r.run(1000);
  TEST_ASSERT_GREATER_THAN(5, r.gif.frames);
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
  r.run(3500);
  int frames = r.gif.frames;
  TEST_ASSERT_INT_WITHIN(1, 40, frames);  // four seconds of it
  EXPECT_WORDS("IT IS OCLOCK HOUR_1", names(r.app.status(r.now).face));
  TEST_ASSERT_EQUAL(13, r.display.lit());  // IT IS OCLOCK HOUR_1 back on the LEDs
  r.run(50000);                            // the rest of minute 0
  TEST_ASSERT_EQUAL(frames, r.gif.frames);
  r.platform.minute = 1;
  r.run(1000);
  r.platform.hour = 14;
  r.platform.minute = 0;
  r.run(5000);
  TEST_ASSERT_INT_WITHIN(2, 2 * frames, r.gif.frames);  // and again the next hour
}

void test_no_hourly_animation_without_a_gif() {
  ClockRig r;
  r.gif.present = false;
  r.platform.hour = 13;
  r.platform.minute = 0;
  r.start();
  r.run(2000);
  TEST_ASSERT_EQUAL(13, r.display.lit());  // just the time, no beating heart every hour
  TEST_ASSERT_EQUAL(1, r.display.shows);
}

void test_a_test_started_during_the_hourly_animation_is_reported() {
  ClockRig r;
  r.platform.hour = 13;
  r.platform.minute = 0;
  r.start();
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
  r.app.runTest("words");
  r.run(50);
  TEST_ASSERT_EQUAL(int(Test::Words), int(r.app.status(r.now).test));
  r.run(24 * 420 + 100);
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
}

void test_stored_settings_are_used_at_begin() {
  ClockRig r;
  r.store.values = {{"wifi", "Cafe\nkawa12345"}, {"tz", "Asia/Tokyo\nJST-9"}, {"bright", "30"}};
  r.start();
  Status s = r.app.status(r.now);
  TEST_ASSERT_EQUAL_STRING("Cafe", s.wifi.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("Asia/Tokyo", s.tzName.c_str());
  TEST_ASSERT_EQUAL(30, s.brightness);
  TEST_ASSERT_EQUAL(30, r.display.brightness);
  TEST_ASSERT_EQUAL_STRING("JST-9", r.platform.applied.back().c_str());
  EXPECT_WORDS("Cafe", r.radio.joins);
}

void test_wifi_and_scan_go_through() {
  ClockRig r;
  r.start();
  std::vector<Network> nets;
  TEST_ASSERT_FALSE(r.app.scan(false, r.now, nets));
  r.run(2500);
  TEST_ASSERT_TRUE(r.app.scan(false, r.now, nets));
  TEST_ASSERT_EQUAL(3, nets.size());
  TEST_ASSERT_TRUE(r.app.changeWifi("Cafe", "kawa12345", r.now));
  TEST_ASSERT_FALSE(r.app.changeWifi("Free", "", r.now));
  TEST_ASSERT_EQUAL(int(WifiPhase::Connecting), int(r.app.wifiState().phase));
  r.run(4000);
  TEST_ASSERT_EQUAL(int(WifiPhase::Connected), int(r.app.wifiState().phase));
  TEST_ASSERT_EQUAL_STRING("Cafe", r.app.status(r.now).wifi.ssid.c_str());
}

void test_uptime_keeps_counting_past_49_days() {
  ClockRig r(0xFFFFF000u);  // 4 seconds before the millisecond counter wraps
  r.start();
  r.run(10000, 100);
  TEST_ASSERT_EQUAL(13, r.app.status(r.now).uptimeSeconds);
  r.app.runTest("words");  // and timing still works after the wrap
  r.run(24 * 420 + 100);
  TEST_ASSERT_EQUAL(int(Test::None), int(r.app.status(r.now).test));
}

void test_the_network_from_config_is_tried_when_the_stored_one_is_gone() {
  ClockRig r;
  r.store.values["wifi"] = "Old\noldpass12";  // set on the page once; that router no longer exists
  r.app.begin(r.now);
  r.run(35000, 100);
  TEST_ASSERT_EQUAL_STRING("Home", r.app.status(r.now).wifi.ssid.c_str());  // "Home" is what config.h holds
  TEST_ASSERT_EQUAL_STRING("Old\noldpass12", r.store.values["wifi"].c_str());
}

void test_clock_without_network_starts_in_setup_mode() {
  ClockRig r(0, ClockRig::noNetwork());
  r.app.setupNetworkName("WordClock-TEST");
  r.start();
  TEST_ASSERT_TRUE(r.app.setupMode());
  TEST_ASSERT_TRUE(r.radio.apOpen);
  TEST_ASSERT_EQUAL_STRING("WordClock-TEST", r.radio.apSsid.c_str());
}

void test_forget_wifi_opens_setup_mode() {
  ClockRig r;
  r.app.setupNetworkName("WordClock-TEST");
  r.start();
  TEST_ASSERT_FALSE(r.app.setupMode());
  r.app.forgetWifi(r.now);
  r.run(100);
  TEST_ASSERT_TRUE(r.app.setupMode());
  TEST_ASSERT_FALSE(r.radio.connected());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_network_from_config_is_tried_when_the_stored_one_is_gone);
  RUN_TEST(test_status_shape_and_defaults);
  RUN_TEST(test_time_is_zero_padded_and_follows_the_clock);
  RUN_TEST(test_face_is_blank_until_time_is_known);
  RUN_TEST(test_brightness_applies_saves_and_redraws);
  RUN_TEST(test_brightness_out_of_range_changes_nothing);
  RUN_TEST(test_timezone_applies_and_saves);
  RUN_TEST(test_time_is_right_in_the_answer_after_a_zone_change);
  RUN_TEST(test_bad_timezone_keeps_settings);
  RUN_TEST(test_test_then_time_comes_back);
  RUN_TEST(test_new_test_replaces_running_one);
  RUN_TEST(test_resume_with_nothing_running);
  RUN_TEST(test_unknown_test);
  RUN_TEST(test_a_test_that_ends_before_the_time_is_known_clears_the_leds);
  RUN_TEST(test_hourly_animation_plays_once_per_hour_and_status_test_stays_null);
  RUN_TEST(test_no_hourly_animation_without_a_gif);
  RUN_TEST(test_a_test_started_during_the_hourly_animation_is_reported);
  RUN_TEST(test_stored_settings_are_used_at_begin);
  RUN_TEST(test_wifi_and_scan_go_through);
  RUN_TEST(test_uptime_keeps_counting_past_49_days);
  RUN_TEST(test_clock_without_network_starts_in_setup_mode);
  RUN_TEST(test_forget_wifi_opens_setup_mode);
  return UNITY_END();
}
