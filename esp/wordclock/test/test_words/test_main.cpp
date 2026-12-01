#include <unity.h>
#include "expect.h"
#include "words.h"

using namespace wc;

void setUp() {}
void tearDown() {}

void test_words_for() {
  EXPECT_WORDS("IT IS OCLOCK HOUR_12", wordsFor(12, 0));
  EXPECT_WORDS("IT IS OCLOCK HOUR_12", wordsFor(0, 4));
  EXPECT_WORDS("IT IS FIVE MINUTES PAST HOUR_1", wordsFor(13, 5));
  EXPECT_WORDS("IT IS THIRTY MINUTES PAST HOUR_9", wordsFor(9, 34));
  EXPECT_WORDS("IT IS TWENTYFIVE MINUTES TO HOUR_10", wordsFor(9, 35));
  EXPECT_WORDS("IT IS FIVE MINUTES TO HOUR_12", wordsFor(23, 59));
  EXPECT_WORDS("IT IS FIFTEEN MINUTES TO HOUR_1", wordsFor(12, 45));
}

void test_every_minute_names_known_words() {
  for (int h = 0; h < 24; h++)
    for (int m = 0; m < 60; m++)
      for (const auto &w : wordsFor(h, m)) TEST_ASSERT_NOT_NULL_MESSAGE(findWord(w), w.c_str());
}

void test_find_word() {
  TEST_ASSERT_EQUAL(130, findWord("IT")->start);
  TEST_ASSERT_EQUAL(131, findWord("IT")->end);
  TEST_ASSERT_NULL(findWord("DISCO"));
}

void test_led_index() {
  TEST_ASSERT_EQUAL(131, ledIndex(0, 0));
  TEST_ASSERT_EQUAL(120, ledIndex(11, 0));
  TEST_ASSERT_EQUAL(108, ledIndex(0, 1));
  TEST_ASSERT_EQUAL(0, ledIndex(11, 10));
  TEST_ASSERT_EQUAL(-1, ledIndex(12, 0));
  TEST_ASSERT_EQUAL(-1, ledIndex(0, 11));
  TEST_ASSERT_EQUAL(-1, ledIndex(-1, 0));
}

void test_reading_order() {
  auto order = wordsInReadingOrder();
  TEST_ASSERT_EQUAL(24, order.size());
  TEST_ASSERT_EQUAL_STRING("IT", order[0].c_str());
  TEST_ASSERT_EQUAL_STRING("IS", order[1].c_str());
  TEST_ASSERT_EQUAL_STRING("OCLOCK", order.back().c_str());
  // The same order the Pi's words test uses (clock_controller.py, reading_position)
  EXPECT_WORDS("IT IS FIFTEEN TWENTY TWENTYFIVE FIVE THIRTY TEN MINUTES PAST TO HOUR_4 HOUR_7 HOUR_12 "
               "HOUR_9 HOUR_5 HOUR_2 HOUR_8 HOUR_11 HOUR_6 HOUR_3 HOUR_1 HOUR_10 OCLOCK", order);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_words_for);
  RUN_TEST(test_every_minute_names_known_words);
  RUN_TEST(test_find_word);
  RUN_TEST(test_led_index);
  RUN_TEST(test_reading_order);
  return UNITY_END();
}
