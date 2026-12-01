#include <unity.h>

#include "hold_button.h"

using namespace wc;

void setUp() {}
void tearDown() {}

// Feeds the button the same state every 10 ms from `from` to `to` (inclusive); returns how often it fired.
static int hold(HoldButton &b, bool pressed, uint32_t from, uint32_t to, uint32_t *firedAt = nullptr) {
  int fired = 0;
  for (uint32_t t = from;; t += 10) {
    if (b.update(pressed, t)) {
      fired++;
      if (firedAt) *firedAt = t;
    }
    if (t == to) break;
  }
  return fired;
}

void test_fires_once_after_three_seconds() {
  HoldButton b;
  TEST_ASSERT_EQUAL(0, hold(b, true, 0, 2990));
  TEST_ASSERT_TRUE(b.update(true, 3000));
  TEST_ASSERT_EQUAL(0, hold(b, true, 3010, 5000));
}

void test_short_press_does_nothing() {
  HoldButton b;
  TEST_ASSERT_EQUAL(0, hold(b, true, 0, 2000));
  TEST_ASSERT_EQUAL(0, hold(b, false, 2010, 2090));
  TEST_ASSERT_EQUAL(0, hold(b, true, 2100, 4000));
}

void test_must_be_released_to_fire_again() {
  HoldButton b;
  TEST_ASSERT_EQUAL(1, hold(b, true, 0, 13000));
  TEST_ASSERT_EQUAL(0, hold(b, false, 13010, 13500));
  uint32_t at = 0;
  TEST_ASSERT_EQUAL(1, hold(b, true, 13510, 16600, &at));
  TEST_ASSERT_EQUAL(13510 + HoldButton::HOLD_MS, at);
}

void test_works_across_millis_wrap() {
  HoldButton b;
  uint32_t at = 0;
  TEST_ASSERT_EQUAL(1, hold(b, true, 0xFFFFF000u, 0xFFFFF000u + 4000, &at));
  TEST_ASSERT_EQUAL(uint32_t(0xFFFFF000u + HoldButton::HOLD_MS), at);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_fires_once_after_three_seconds);
  RUN_TEST(test_short_press_does_nothing);
  RUN_TEST(test_must_be_released_to_fire_again);
  RUN_TEST(test_works_across_millis_wrap);
  return UNITY_END();
}
