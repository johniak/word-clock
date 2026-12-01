#include <unity.h>
#include "expect.h"
#include "fakes.h"
#include "wifi_rules.h"

using namespace wc;

void setUp() {}
void tearDown() {}

// A clock that knows "Home" and has "Cafe" and the open "Free" in range.
struct Rig {
  FakeRadio radio;
  MemoryStore store;
  Settings settings{"Home", "homepass1", "Europe/Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3", 100};
  Wifi wifi{radio, store, settings};
  uint32_t now = 0;

  explicit Rig(uint32_t start = 0) : now(start) {
    radio.networks = {{"Home", "homepass1", -50, true}, {"Cafe", "kawa12345", -60, true}, {"Free", "", -70, false}};
    radio.now = now;
  }
  void run(uint32_t ms, uint32_t stepMs = 100) {  // steps the clock forward
    for (uint32_t end = now + ms; int32_t(end - now) > 0;) {
      now += stepMs;
      radio.now = now;
      wifi.step(now);
    }
  }
  void online() {  // start and wait until it is on its saved network
    wifi.begin(now);
    run(3000);
    TEST_ASSERT_TRUE(wifi.status().connected);
  }
  // Runs until the change is no longer "connecting"; returns how long that took.
  uint32_t settle(uint32_t limitMs = 80000) {
    uint32_t start = now;
    while (wifi.state().phase == WifiPhase::Connecting && now - start < limitMs) run(100);
    return now - start;
  }
  std::string stored() { return store.values.count("wifi") ? store.values["wifi"] : "(nothing)"; }
};

static const char *phase(const Wifi &w) {
  switch (w.state().phase) {
    case WifiPhase::Idle: return "idle";
    case WifiPhase::Connecting: return "connecting";
    case WifiPhase::Connected: return "connected";
    case WifiPhase::Failed: return "failed";
  }
  return "?";
}

void test_begin_joins_the_saved_network() {
  Rig r;
  r.online();
  EXPECT_WORDS("Home", r.radio.joins);
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("192.168.1.41", r.wifi.status().ip.c_str());
  TEST_ASSERT_EQUAL(-50, r.wifi.status().rssi);
  TEST_ASSERT_EQUAL_STRING("idle", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("", r.wifi.state().ssid.c_str());
}

void test_no_credentials_never_joins() {
  Rig r;
  r.settings.ssid = r.settings.password = "";
  r.wifi.begin(r.now);
  r.run(600000, 600);
  TEST_ASSERT_TRUE(r.radio.joins.empty());
  TEST_ASSERT_EQUAL_STRING("idle", phase(r.wifi));
  TEST_ASSERT_FALSE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("", r.wifi.status().ssid.c_str());
}

void test_good_password_connects_and_saves() {
  Rig r;
  r.online();
  TEST_ASSERT_TRUE(r.wifi.change("Cafe", "kawa12345", r.now));
  TEST_ASSERT_EQUAL_STRING("connecting", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Cafe", r.wifi.state().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.wifi.state().ip.c_str());
  r.run(900);
  EXPECT_WORDS("Home", r.radio.joins);  // not yet: the 202 answer has to get out first
  r.run(200);
  EXPECT_WORDS("Home Cafe", r.radio.joins);
  uint32_t took = r.settle();
  TEST_ASSERT_LESS_THAN(4000, took);
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Cafe", r.wifi.state().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("192.168.1.42", r.wifi.state().ip.c_str());
  TEST_ASSERT_EQUAL_STRING("Cafe\nkawa12345", r.stored().c_str());
  TEST_ASSERT_EQUAL_STRING("Cafe", r.settings.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("kawa12345", r.settings.password.c_str());
  TEST_ASSERT_EQUAL_STRING("Cafe", r.wifi.status().ssid.c_str());
}

void test_wrong_password_goes_back() {
  Rig r;
  r.online();
  TEST_ASSERT_TRUE(r.wifi.change("Cafe", "wrong-password", r.now));
  r.run(30500);
  TEST_ASSERT_EQUAL_STRING("connecting", phase(r.wifi));  // still trying the new one
  EXPECT_WORDS("Home Cafe", r.radio.joins);
  uint32_t took = r.settle();
  TEST_ASSERT_LESS_OR_EQUAL(51000 - 30500, took);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Cafe", r.wifi.state().ssid.c_str());
  EXPECT_WORDS("Home Cafe Home", r.radio.joins);
  TEST_ASSERT_TRUE(r.wifi.status().connected);  // "failed" is only reported once the clock is back
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("(nothing)", r.stored().c_str());
  TEST_ASSERT_EQUAL_STRING("Home", r.settings.ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("homepass1", r.settings.password.c_str());
}

void test_wrong_password_and_the_old_network_is_gone() {
  Rig r;
  r.online();
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.run(20000);
  r.radio.networks.erase(r.radio.networks.begin());  // "Home" goes away meanwhile
  uint32_t took = 20000 + r.settle();
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_UINT32_WITHIN(300, 51000, took);  // 1 s + 30 s + 20 s
  TEST_ASSERT_EQUAL_STRING("Home", r.settings.ssid.c_str());
}

void test_wrong_password_for_the_network_it_is_already_on() {
  Rig r;
  r.radio.lingerMs = 500;  // the chip still reports the old link for a moment after a new join
  r.online();
  TEST_ASSERT_TRUE(r.wifi.change("Home", "not-the-password", r.now));
  for (int i = 0; i < 800 && r.wifi.state().phase == WifiPhase::Connecting; i++) r.run(100);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));  // never "connected" on the lingering link
  TEST_ASSERT_EQUAL_STRING("(nothing)", r.stored().c_str());
  TEST_ASSERT_EQUAL_STRING("homepass1", r.settings.password.c_str());
  EXPECT_WORDS("Home Home Home", r.radio.joins);
  TEST_ASSERT_TRUE(r.wifi.status().connected);  // back on it with the password that works
}

void test_right_password_for_the_network_it_is_already_on() {
  Rig r;
  r.radio.lingerMs = 500;
  r.online();
  r.wifi.change("Home", "homepass1", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("192.168.1.42", r.wifi.state().ip.c_str());  // the address from the new join
}

void test_wrong_password_with_no_previous_network() {
  Rig r;
  r.settings.ssid = r.settings.password = "";
  r.wifi.begin(r.now);
  r.wifi.change("Cafe", "wrong-password", r.now);
  uint32_t took = r.settle();
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_UINT32_WITHIN(200, 31000, took);
  EXPECT_WORDS("Cafe", r.radio.joins);
  TEST_ASSERT_EQUAL_STRING("", r.settings.ssid.c_str());
}

void test_second_change_while_connecting_is_refused() {
  Rig r;
  r.online();
  TEST_ASSERT_TRUE(r.wifi.change("Cafe", "kawa12345", r.now));
  TEST_ASSERT_FALSE(r.wifi.change("Free", "", r.now));
  r.run(500);
  TEST_ASSERT_FALSE(r.wifi.change("Free", "", r.now));
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Cafe", r.wifi.state().ssid.c_str());
  EXPECT_WORDS("Home Cafe", r.radio.joins);
}

void test_change_allowed_again_after_failed_or_connected() {
  Rig r;
  r.online();
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.settle();
  TEST_ASSERT_TRUE(r.wifi.change("Cafe", "kawa12345", r.now));
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_TRUE(r.wifi.change("Home", "homepass1", r.now));
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Home\nhomepass1", r.stored().c_str());
}

void test_open_network_joins_with_empty_password() {
  Rig r;
  r.online();
  r.wifi.change("Free", "", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Free\n", r.stored().c_str());
}

void test_state_keeps_the_last_result() {
  Rig r;
  r.online();
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.settle();
  r.run(3600000, 1000);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Cafe", r.wifi.state().ssid.c_str());
  EXPECT_WORDS("Home Cafe Home", r.radio.joins);  // and it did not keep retrying
}

void test_connected_is_still_reported_when_saving_fails() {
  Rig r;
  r.online();
  r.store.failWrites = true;
  r.wifi.change("Cafe", "kawa12345", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));  // the clock is on it; it will ask again after a restart
}

// ---- scanning ----

static bool scan(Rig &r, std::vector<Network> &out, bool refresh = false) { return r.wifi.scan(refresh, r.now, out); }

static Strings ssids(const std::vector<Network> &nets) {
  Strings out;
  for (const auto &n : nets) out.push_back(n.ssid);
  return out;
}

void test_first_scan_starts_and_reports_scanning() {
  Rig r;
  r.online();
  std::vector<Network> nets;
  TEST_ASSERT_FALSE(scan(r, nets));
  TEST_ASSERT_FALSE(scan(r, nets));  // asking again does not start another one
  r.run(1000);
  TEST_ASSERT_EQUAL(1, r.radio.scans);
  TEST_ASSERT_FALSE(scan(r, nets));
  r.run(1500);
  TEST_ASSERT_TRUE(scan(r, nets));
  TEST_ASSERT_EQUAL(1, r.radio.scans);
}

void test_scan_result_is_sorted_deduped_without_hidden() {
  Rig r;
  r.radio.scanResults = {{"Cafe", -80, true}, {"", -30, true}, {"Home", -50, true}, {"Cafe", -60, true}, {"Free", -70, false}};
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(2500);
  TEST_ASSERT_TRUE(scan(r, nets));
  EXPECT_WORDS("Home Cafe Free", ssids(nets));
  TEST_ASSERT_EQUAL(-60, nets[1].rssi);
  TEST_ASSERT_TRUE(nets[1].secure);
  TEST_ASSERT_FALSE(nets[2].secure);
}

void test_fresh_result_is_reused_for_15_s() {
  Rig r;
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(2500);
  TEST_ASSERT_TRUE(scan(r, nets));
  r.run(14000);
  TEST_ASSERT_TRUE(scan(r, nets));
  TEST_ASSERT_EQUAL(1, r.radio.scans);
  r.run(1500);
  TEST_ASSERT_FALSE(scan(r, nets));  // older than 15 s: a new scan
  r.run(200);
  TEST_ASSERT_EQUAL(2, r.radio.scans);
}

void test_refresh_restarts_a_finished_scan() {
  Rig r;
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(2500);
  TEST_ASSERT_FALSE(scan(r, nets, true));
  TEST_ASSERT_FALSE(scan(r, nets, true));  // refresh while one runs does not restart it
  r.run(200);
  TEST_ASSERT_EQUAL(2, r.radio.scans);
  r.run(2500);
  TEST_ASSERT_TRUE(scan(r, nets));
}

void test_scan_slower_than_15_s_is_still_delivered() {
  Rig r;
  r.radio.scanDelayMs = 17000;
  r.radio.scanResults = {{"Home", -50, true}};
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(17500);
  TEST_ASSERT_TRUE(scan(r, nets));  // fresh counts from when it finished
  EXPECT_WORDS("Home", ssids(nets));
  TEST_ASSERT_EQUAL(1, r.radio.scans);
}

void test_failed_scan_gives_empty_list_and_can_run_again() {
  Rig r;
  r.radio.scanFails = true;
  r.radio.scanResults = {{"Home", -50, true}};
  r.online();
  std::vector<Network> nets = {{"stale", 0, false}};
  scan(r, nets);
  r.run(2500);
  TEST_ASSERT_TRUE(scan(r, nets));
  TEST_ASSERT_TRUE(nets.empty());
  r.radio.scanFails = false;
  TEST_ASSERT_FALSE(scan(r, nets, true));
  r.run(2500);
  TEST_ASSERT_TRUE(scan(r, nets));
  EXPECT_WORDS("Home", ssids(nets));
}

void test_scan_over_20_s_gives_empty_list() {
  Rig r;
  r.radio.scanDelayMs = 3600000;
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(19500);
  TEST_ASSERT_FALSE(scan(r, nets));
  r.run(1000);
  TEST_ASSERT_TRUE(scan(r, nets));
  TEST_ASSERT_TRUE(nets.empty());
}

void test_no_scan_starts_during_a_change() {
  Rig r;
  r.radio.scanResults = {{"Home", -50, true}};
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(2500);
  r.run(20000);  // the result is stale now
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.run(5000);
  TEST_ASSERT_TRUE(scan(r, nets, true));  // the old list, and no new scan
  EXPECT_WORDS("Home", ssids(nets));
  r.run(500);
  TEST_ASSERT_EQUAL(1, r.radio.scans);
}

void test_change_waits_for_a_running_scan() {
  Rig r;
  r.radio.scanDelayMs = 4000;
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(500);
  r.wifi.change("Cafe", "kawa12345", r.now);
  r.run(3000);
  EXPECT_WORDS("Home", r.radio.joins);  // joining while the radio scans would fail on the chip
  r.run(1000);
  EXPECT_WORDS("Home Cafe", r.radio.joins);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
}

// ----- staying on the network without anyone asking -----

void test_rejoins_its_network_after_the_link_drops() {
  Rig r;
  r.online();
  r.radio.drop();
  r.run(29000);
  EXPECT_WORDS("Home", r.radio.joins);  // gives the radio's own reconnect half a minute first
  TEST_ASSERT_FALSE(r.wifi.status().connected);
  r.run(4000);
  EXPECT_WORDS("Home Home", r.radio.joins);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("idle", phase(r.wifi));  // nobody asked for a change, so none is reported
  r.run(120000);
  EXPECT_WORDS("Home Home", r.radio.joins);  // and it leaves a working link alone
}

void test_keeps_trying_while_its_network_is_away() {
  Rig r;
  r.radio.networks.erase(r.radio.networks.begin());  // "Home" is off
  r.wifi.begin(r.now);
  r.run(300000, 500);
  TEST_ASSERT_INT_WITHIN(1, 11, r.radio.joins.size());  // at the start, then every 30 s
  for (const auto &ssid : r.radio.joins) TEST_ASSERT_EQUAL_STRING("Home", ssid.c_str());
  TEST_ASSERT_FALSE(r.wifi.status().connected);
  r.radio.networks.push_back({"Home", "homepass1", -50, true});  // and comes back
  r.run(33000);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("idle", phase(r.wifi));
}

void test_the_rejoin_waits_for_a_running_scan() {
  Rig r;
  r.online();
  r.radio.drop();
  r.run(29500);
  std::vector<Network> nets;
  scan(r, nets);  // runs for 2 s
  r.run(1500);
  EXPECT_WORDS("Home", r.radio.joins);
  r.run(2500);
  EXPECT_WORDS("Home Home", r.radio.joins);
}

void test_tries_the_network_from_config_when_the_saved_one_is_gone() {
  Rig r;
  r.settings.ssid = "Old";  // saved from the page long ago; that router is gone
  r.settings.password = "oldpass12";
  r.wifi.fallback("Home", "homepass1");  // what config.h says now
  r.wifi.begin(r.now);
  r.run(35000);
  EXPECT_WORDS("Old Home", r.radio.joins);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
  TEST_ASSERT_EQUAL(0, r.store.writes);  // the saved network stays the one the clock prefers
  TEST_ASSERT_EQUAL_STRING("Old", r.settings.ssid.c_str());
  r.run(120000);
  EXPECT_WORDS("Old Home", r.radio.joins);
}

void test_takes_turns_between_the_saved_network_and_the_one_from_config() {
  Rig r;
  r.settings.ssid = "Old";
  r.settings.password = "oldpass12";
  r.wifi.fallback("New", "newpass12");
  r.wifi.begin(r.now);
  r.run(125000);  // neither is in range
  EXPECT_WORDS("Old New Old New Old", r.radio.joins);
  r.radio.networks.push_back({"Old", "oldpass12", -55, true});
  r.run(65000);
  TEST_ASSERT_EQUAL_STRING("Old", r.wifi.status().ssid.c_str());
}

void test_a_dropped_link_tries_the_saved_network_before_the_one_from_config() {
  Rig r;
  r.wifi.fallback("Cafe", "kawa12345");
  r.online();
  r.radio.drop();
  r.run(33000);
  EXPECT_WORDS("Home Home", r.radio.joins);
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
}

void test_config_holding_the_saved_network_is_not_a_second_network() {
  Rig r;
  r.wifi.fallback("Home", "homepass1");
  r.radio.networks.erase(r.radio.networks.begin());
  r.wifi.begin(r.now);
  r.run(65000);
  EXPECT_WORDS("Home Home Home", r.radio.joins);
}

void test_a_failed_change_is_followed_by_rejoins_of_the_old_network() {
  Rig r;
  r.online();
  r.radio.networks.erase(r.radio.networks.begin());  // "Home" goes away during the change
  r.wifi.change("Cafe", "wrong-password", r.now);
  uint32_t took = r.settle();
  TEST_ASSERT_UINT32_WITHIN(1500, 51000, took);  // the change itself is not cut short or stretched
  size_t joinsAfterChange = r.radio.joins.size();
  r.radio.networks.push_back({"Home", "homepass1", -50, true});
  r.run(35000);
  TEST_ASSERT_EQUAL(joinsAfterChange + 1, r.radio.joins.size());
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));  // the page still learns what happened to its change
}

void test_wrong_password_while_on_the_config_network_goes_back_to_it() {
  Rig r;
  r.settings.ssid = "Old";  // the saved network is gone; the clock runs on the one from config.h
  r.settings.password = "oldpass12";
  r.wifi.fallback("Home", "homepass1");
  r.wifi.begin(r.now);
  r.run(35000);
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
  r.wifi.change("Cafe", "wrong-password", r.now);
  uint32_t took = r.settle();
  r.run(200);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_UINT32_WITHIN(1700, 32500, took);  // straight back to the network that worked, not to the dead one
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("(nothing)", r.stored().c_str());
}

void test_wrong_password_for_the_config_network_it_is_on() {
  Rig r;
  r.radio.lingerMs = 3000;
  r.settings.ssid = "Old";
  r.settings.password = "oldpass12";
  r.wifi.fallback("Home", "homepass1");
  r.wifi.begin(r.now);
  r.run(35000);
  r.wifi.change("Home", "wrong-password", r.now);
  uint32_t took = r.settle();
  r.run(200);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_UINT32_WITHIN(1700, 32500, took);
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("(nothing)", r.stored().c_str());
}

void test_way_back_is_the_saved_network_when_none_has_worked_yet() {
  Rig r;
  r.radio.networks.erase(r.radio.networks.begin());  // "Home" is off at the start
  r.wifi.begin(r.now);
  r.run(5000);
  r.radio.networks.push_back({"Home", "homepass1", -50, true});
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.settle();
  r.run(200);
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Home", r.wifi.status().ssid.c_str());
}

void test_works_across_millis_wrap() {
  Rig r(0xFFFFF000u);
  r.online();
  std::vector<Network> nets;
  scan(r, nets);
  r.run(2500);
  TEST_ASSERT_TRUE(scan(r, nets));
  r.wifi.change("Cafe", "wrong-password", r.now);
  uint32_t took = r.settle();
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_UINT32_WITHIN(1700, 32500, took);  // 1 s + 30 s + the way back
  r.wifi.change("Cafe", "kawa12345", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
}

/* The clock's own setup network ------------------------------------------------------------------ */

static void noNetwork(Rig &r) {  // a clock with nothing saved and nothing in config.h
  r.settings.ssid = "";
  r.settings.password = "";
  r.wifi.accessPoint("WordClock-TEST");
  r.wifi.begin(r.now);
  r.run(1000);
}

static void routerOff(Rig &r) {
  r.radio.networks.erase(r.radio.networks.begin());  // "Home"
  r.radio.drop();
}

static void routerOn(Rig &r) { r.radio.networks.insert(r.radio.networks.begin(), {"Home", "homepass1", -50, true}); }

static void lostItsNetwork(Rig &r) {  // on "Home", then the router went away long enough to open setup
  r.wifi.accessPoint("WordClock-TEST");
  r.online();
  routerOff(r);
  r.run(Wifi::SETUP_AFTER_MS + 1000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
}

void test_no_network_opens_setup_at_start() {
  Rig r;
  noNetwork(r);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  TEST_ASSERT_TRUE(r.radio.apOpen);
  TEST_ASSERT_EQUAL_STRING("WordClock-TEST", r.radio.apSsid.c_str());
  TEST_ASSERT_EQUAL(0, r.radio.joins.size());
}

void test_without_a_name_setup_never_opens() {
  Rig r;
  r.settings.ssid = "";
  r.wifi.begin(r.now);
  r.run(400000, 1000);
  TEST_ASSERT_FALSE(r.wifi.setupMode());
  TEST_ASSERT_FALSE(r.radio.apOpen);
}

void test_lost_network_opens_setup_after_three_minutes() {
  Rig r;
  r.wifi.accessPoint("WordClock-TEST");
  r.online();
  routerOff(r);
  r.run(Wifi::SETUP_AFTER_MS - 1000);
  TEST_ASSERT_FALSE(r.wifi.setupMode());
  r.run(2000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  TEST_ASSERT_TRUE(r.radio.apOpen);
}

void test_failed_change_in_normal_mode_does_not_open_setup_early() {
  Rig r;
  r.wifi.accessPoint("WordClock-TEST");
  r.online();
  routerOff(r);
  r.run(150000);
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  r.run(Wifi::SETUP_AFTER_MS - 10000);  // the count starts again after the change
  TEST_ASSERT_FALSE(r.wifi.setupMode());
  r.run(15000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
}

void test_setup_retries_every_five_minutes_only_without_clients() {
  Rig r;
  lostItsNetwork(r);
  r.radio.apClients = 1;
  size_t joins = r.radio.joins.size();
  r.run(600000, 1000);
  TEST_ASSERT_EQUAL(joins, r.radio.joins.size());
  r.radio.apClients = 0;  // the phone left: five minutes with nobody, then a try
  r.run(Wifi::SETUP_RETRY_MS - 1000);
  TEST_ASSERT_EQUAL(joins, r.radio.joins.size());
  r.run(2000);
  TEST_ASSERT_EQUAL(joins + 1, r.radio.joins.size());
  TEST_ASSERT_EQUAL_STRING("Home", r.radio.joins.back().c_str());
}

void test_retry_that_fails_stops_joining() {
  Rig r;
  lostItsNetwork(r);
  size_t joins = r.radio.joins.size();
  r.run(Wifi::SETUP_RETRY_MS + 200);
  TEST_ASSERT_EQUAL(joins + 1, r.radio.joins.size());
  int stops = r.radio.stopJoins;
  r.run(Wifi::SETUP_TRY_MS - 2000);  // the try began up to 1.5 s before the last run ended
  TEST_ASSERT_EQUAL(stops, r.radio.stopJoins);
  r.run(3000);
  TEST_ASSERT_EQUAL(stops + 1, r.radio.stopJoins);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
}

void test_client_arriving_mid_retry_stops_it() {
  Rig r;
  lostItsNetwork(r);
  r.run(Wifi::SETUP_RETRY_MS + 200);
  int stops = r.radio.stopJoins;
  r.radio.apClients = 1;
  r.run(200);
  TEST_ASSERT_EQUAL(stops + 1, r.radio.stopJoins);
}

void test_router_back_closes_setup() {
  Rig r;
  lostItsNetwork(r);
  routerOn(r);
  r.run(Wifi::SETUP_RETRY_MS + 3000);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_FALSE(r.wifi.setupMode());  // nobody has been on it for far longer than a minute
  TEST_ASSERT_FALSE(r.radio.apOpen);
}

void test_change_in_setup_saves_and_finish_closes_after_three_seconds() {
  Rig r;
  noNetwork(r);
  r.radio.apClients = 1;
  r.wifi.change("Cafe", "kawa12345", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_EQUAL_STRING("Cafe\nkawa12345", r.stored().c_str());
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  r.wifi.finishSetup(r.now);
  r.run(Wifi::FINISH_DELAY_MS - 1000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  r.run(1500);
  TEST_ASSERT_FALSE(r.wifi.setupMode());
  TEST_ASSERT_FALSE(r.radio.apOpen);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
}

void test_finish_without_network_changes_nothing() {
  Rig r;
  noNetwork(r);
  r.radio.apClients = 1;
  r.wifi.finishSetup(r.now);
  r.run(5000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  r.wifi.change("Cafe", "kawa12345", r.now);  // a finish sent too early is not kept for later
  r.settle();
  r.run(5000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
}

void test_failed_change_in_setup_stays_in_setup() {
  Rig r;
  lostItsNetwork(r);
  r.radio.apClients = 1;
  int stops = r.radio.stopJoins;
  r.wifi.change("Cafe", "wrong-password", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("failed", phase(r.wifi));
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  TEST_ASSERT_EQUAL_STRING("Cafe", r.radio.joins.back().c_str());  // no way back to "Home"
  TEST_ASSERT_TRUE(r.radio.stopJoins > stops);
}

void test_phone_connected_keeps_setup_open() {
  Rig r;
  noNetwork(r);
  r.radio.apClients = 1;
  r.wifi.change("Cafe", "kawa12345", r.now);
  r.settle();
  r.run(120000, 1000);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  r.radio.apClients = 0;  // the phone went home without finishing
  r.run(Wifi::SETUP_IDLE_MS + 1000, 1000);
  TEST_ASSERT_FALSE(r.wifi.setupMode());
}

void test_forget_drops_saved_network_and_opens_setup() {
  Rig r;
  r.wifi.accessPoint("WordClock-TEST");
  r.online();
  r.wifi.forget(r.now);
  r.run(200);
  TEST_ASSERT_TRUE(r.wifi.setupMode());
  TEST_ASSERT_EQUAL_STRING("\n", r.stored().c_str());
  TEST_ASSERT_FALSE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("", r.settings.ssid.c_str());
  size_t joins = r.radio.joins.size();
  r.run(Wifi::SETUP_RETRY_MS * 2, 1000);  // nothing left to try
  TEST_ASSERT_EQUAL(joins, r.radio.joins.size());
}

void test_forget_keeps_config_network_for_retries() {
  Rig r;
  r.wifi.accessPoint("WordClock-TEST");
  r.wifi.fallback("Cafe", "kawa12345");
  r.online();
  r.wifi.forget(r.now);
  r.run(200);
  r.run(Wifi::SETUP_RETRY_MS + 500);
  TEST_ASSERT_EQUAL_STRING("Cafe", r.radio.joins.back().c_str());
  r.run(Wifi::SETUP_IDLE_MS + 3000);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_FALSE(r.wifi.setupMode());
  r.radio.drop();  // with no saved network, the rejoins still go to the one from config.h
  r.run(Wifi::REJOIN_MS + 3000);
  TEST_ASSERT_EQUAL_STRING("Cafe", r.radio.joins.back().c_str());
  TEST_ASSERT_TRUE(r.wifi.status().connected);
}

void test_change_in_setup_tries_again_after_a_missed_attempt() {
  Rig r;
  noNetwork(r);
  r.radio.apClients = 1;
  r.radio.failJoins = 1;  // the radio does not retry by itself while the setup network is open
  r.wifi.change("Cafe", "kawa12345", r.now);
  r.settle();
  TEST_ASSERT_EQUAL_STRING("connected", phase(r.wifi));
  TEST_ASSERT_TRUE(r.radio.joins.size() >= 2);
}

void test_device_left_on_setup_network_does_not_block_retries_forever() {
  Rig r;
  lostItsNetwork(r);
  r.radio.apClients = 1;  // a laptop that remembers the open network and stays on it
  routerOn(r);
  r.run(Wifi::SETUP_FORCED_RETRY_MS + Wifi::SETUP_TRY_MS, 1000);
  TEST_ASSERT_TRUE(r.wifi.status().connected);
  TEST_ASSERT_EQUAL_STRING("Home", r.radio.joins.back().c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_begin_joins_the_saved_network);
  RUN_TEST(test_no_credentials_never_joins);
  RUN_TEST(test_good_password_connects_and_saves);
  RUN_TEST(test_wrong_password_goes_back);
  RUN_TEST(test_wrong_password_and_the_old_network_is_gone);
  RUN_TEST(test_wrong_password_for_the_network_it_is_already_on);
  RUN_TEST(test_right_password_for_the_network_it_is_already_on);
  RUN_TEST(test_wrong_password_with_no_previous_network);
  RUN_TEST(test_second_change_while_connecting_is_refused);
  RUN_TEST(test_change_allowed_again_after_failed_or_connected);
  RUN_TEST(test_open_network_joins_with_empty_password);
  RUN_TEST(test_state_keeps_the_last_result);
  RUN_TEST(test_connected_is_still_reported_when_saving_fails);
  RUN_TEST(test_first_scan_starts_and_reports_scanning);
  RUN_TEST(test_scan_result_is_sorted_deduped_without_hidden);
  RUN_TEST(test_fresh_result_is_reused_for_15_s);
  RUN_TEST(test_refresh_restarts_a_finished_scan);
  RUN_TEST(test_scan_slower_than_15_s_is_still_delivered);
  RUN_TEST(test_failed_scan_gives_empty_list_and_can_run_again);
  RUN_TEST(test_scan_over_20_s_gives_empty_list);
  RUN_TEST(test_no_scan_starts_during_a_change);
  RUN_TEST(test_change_waits_for_a_running_scan);
  RUN_TEST(test_rejoins_its_network_after_the_link_drops);
  RUN_TEST(test_keeps_trying_while_its_network_is_away);
  RUN_TEST(test_the_rejoin_waits_for_a_running_scan);
  RUN_TEST(test_tries_the_network_from_config_when_the_saved_one_is_gone);
  RUN_TEST(test_takes_turns_between_the_saved_network_and_the_one_from_config);
  RUN_TEST(test_a_dropped_link_tries_the_saved_network_before_the_one_from_config);
  RUN_TEST(test_config_holding_the_saved_network_is_not_a_second_network);
  RUN_TEST(test_a_failed_change_is_followed_by_rejoins_of_the_old_network);
  RUN_TEST(test_wrong_password_while_on_the_config_network_goes_back_to_it);
  RUN_TEST(test_wrong_password_for_the_config_network_it_is_on);
  RUN_TEST(test_way_back_is_the_saved_network_when_none_has_worked_yet);
  RUN_TEST(test_works_across_millis_wrap);
  RUN_TEST(test_no_network_opens_setup_at_start);
  RUN_TEST(test_without_a_name_setup_never_opens);
  RUN_TEST(test_lost_network_opens_setup_after_three_minutes);
  RUN_TEST(test_failed_change_in_normal_mode_does_not_open_setup_early);
  RUN_TEST(test_setup_retries_every_five_minutes_only_without_clients);
  RUN_TEST(test_retry_that_fails_stops_joining);
  RUN_TEST(test_client_arriving_mid_retry_stops_it);
  RUN_TEST(test_router_back_closes_setup);
  RUN_TEST(test_change_in_setup_saves_and_finish_closes_after_three_seconds);
  RUN_TEST(test_finish_without_network_changes_nothing);
  RUN_TEST(test_failed_change_in_setup_stays_in_setup);
  RUN_TEST(test_phone_connected_keeps_setup_open);
  RUN_TEST(test_forget_drops_saved_network_and_opens_setup);
  RUN_TEST(test_forget_keeps_config_network_for_retries);
  RUN_TEST(test_change_in_setup_tries_again_after_a_missed_attempt);
  RUN_TEST(test_device_left_on_setup_network_does_not_block_retries_forever);
  return UNITY_END();
}
