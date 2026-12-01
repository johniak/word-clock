#include <unity.h>
#include "expect.h"
#include "face.h"
#include "fakes.h"
#include "tests.h"

using namespace wc;

void setUp() {}
void tearDown() {}

static Strings names(const std::vector<FaceWord> &face) {
  Strings out;
  for (const auto &f : face) out.push_back(f.word);
  return out;
}

void test_face_draws_once_per_change() {
  FakeDisplay d;
  Face face(d, [] { return 0x00FF00u; });
  face.show(13, 5, false);
  face.show(13, 5, false);
  TEST_ASSERT_EQUAL(1, d.shows);
  EXPECT_WORDS("IT IS FIVE MINUTES PAST HOUR_1", names(face.words()));
  TEST_ASSERT_EQUAL_HEX32(0x00FF00, d.pixels[130]);
  TEST_ASSERT_EQUAL_HEX32(0x00FF00, d.pixels[131]);
  TEST_ASSERT_EQUAL_HEX32(0, d.pixels[0]);
  // IT 2 + IS 2 + FIVE 4 + MINUTES 7 + PAST 4 + HOUR_1 3
  TEST_ASSERT_EQUAL(22, d.lit());
}

void test_force_keeps_colours() {
  FakeDisplay d;
  uint32_t next = 1;
  Face face(d, [&] { return next++; });
  face.show(13, 5, false);
  auto before = face.words();
  face.show(13, 5, true);
  TEST_ASSERT_EQUAL(2, d.shows);
  for (size_t i = 0; i < before.size(); i++) TEST_ASSERT_EQUAL_HEX32(before[i].rgb, face.words()[i].rgb);
}

void test_new_words_new_colours() {
  FakeDisplay d;
  uint32_t next = 1;
  Face face(d, [&] { return next++; });
  face.show(13, 5, false);
  face.show(13, 10, false);
  TEST_ASSERT_EQUAL(2, d.shows);
  TEST_ASSERT_EQUAL_HEX32(7, face.words()[0].rgb);  // six words picked before, this is the seventh pick
  EXPECT_WORDS("IT IS TEN MINUTES PAST HOUR_1", names(face.words()));
  TEST_ASSERT_EQUAL_HEX32(0, d.pixels[98]);  // FIVE is off again
}

void test_blank_clears() {
  FakeDisplay d;
  Face face(d, [] { return 0xFFFFFFu; });
  face.show(13, 5, false);
  face.blank();
  TEST_ASSERT_EQUAL(0, d.lit());
  TEST_ASSERT_TRUE(face.words().empty());
  face.blank();  // nothing new to draw
  TEST_ASSERT_EQUAL(2, d.shows);
  face.show(13, 5, false);  // and the time comes back
  TEST_ASSERT_EQUAL(22, d.lit());
}

// Steps the runner once per millisecond from `from` up to and including `to`; returns the time it ended, or -1.
static long runUntil(TestRunner &t, uint32_t from, uint32_t to) {
  for (uint32_t now = from; now <= to; now++)
    if (!t.step(now)) return now;
  return -1;
}

void test_leds_test_timing() {
  FakeDisplay d;
  TestRunner t(d, [] { return 0xFFFFFFu; }, nullptr);
  t.start(Test::Leds, 1000);
  TEST_ASSERT_EQUAL(int(Test::Leds), int(t.current()));
  const uint32_t rowColors[] = {0xFF0000, 0x00FF00, 0x0000FF};
  for (int i = 0; i < NUM_LEDS; i++) {
    TEST_ASSERT_EQUAL(-1, runUntil(t, 1000 + 16 * i, 1000 + 16 * i + 15));
    TEST_ASSERT_EQUAL_HEX32(rowColors[(i / WIDTH) % 3], d.pixels[i]);
    if (i >= WIDTH) TEST_ASSERT_EQUAL_HEX32(0, d.pixels[i - WIDTH]);
    if (i + 1 < NUM_LEDS) TEST_ASSERT_EQUAL_HEX32(0, d.pixels[i + 1]);
    TEST_ASSERT_EQUAL(i + 1, d.shows);
  }
  const uint32_t fills[] = {0x260000, 0x002600, 0x000026, 0x262626};
  uint32_t t0 = 1000 + 16 * NUM_LEDS;
  for (int j = 0; j < 4; j++) {
    TEST_ASSERT_EQUAL(-1, runUntil(t, t0 + 550 * j, t0 + 550 * j + 549));
    TEST_ASSERT_EQUAL_HEX32(fills[j], d.pixels[0]);
    TEST_ASSERT_EQUAL_HEX32(fills[j], d.pixels[131]);
  }
  TEST_ASSERT_FALSE(t.step(t0 + 4 * 550));
  TEST_ASSERT_EQUAL(int(Test::None), int(t.current()));
  TEST_ASSERT_TRUE(t.step(t0 + 4 * 550 + 1));  // "ended" is reported once
}

void test_words_test_order() {
  FakeDisplay d;
  TestRunner t(d, [] { return 0x00FFFFu; }, nullptr);
  t.start(Test::Words, 0);
  auto order = wordsInReadingOrder();
  for (int k = 0; k < 24; k++) {
    TEST_ASSERT_EQUAL(-1, runUntil(t, 420 * k, 420 * k + 419));
    const WordSpan *span = findWord(order[k]);
    TEST_ASSERT_EQUAL_MESSAGE(span->end - span->start + 1, d.lit(), order[k].c_str());
    TEST_ASSERT_EQUAL_HEX32(0x00FFFF, d.pixels[span->start]);
    TEST_ASSERT_EQUAL_HEX32(0x00FFFF, d.pixels[span->end]);
  }
  TEST_ASSERT_FALSE(t.step(24 * 420));
}

void test_gif_test_runs_4_seconds() {
  FakeDisplay d;
  FakeGif gif;
  TestRunner t(d, [] { return 0u; }, &gif);
  t.start(Test::Gif, 500);
  TEST_ASSERT_EQUAL(4500, runUntil(t, 500, 9000));
  TEST_ASSERT_EQUAL(40, gif.frames);
  TEST_ASSERT_EQUAL(1, gif.restarts);
}

void test_gif_test_without_gif_beats() {
  FakeDisplay d;
  FakeGif gif;
  gif.present = false;
  TestRunner t(d, [] { return 0u; }, &gif);
  t.start(Test::Gif, 0);
  t.step(0);
  TEST_ASSERT_EQUAL_HEX32(0xFF0000, d.pixels[ledIndex(5, 10)]);  // the tip of the big heart
  TEST_ASSERT_EQUAL_HEX32(0, d.pixels[ledIndex(0, 0)]);
  TEST_ASSERT_EQUAL(-1, runUntil(t, 1, 519));
  TEST_ASSERT_EQUAL(1, d.shows);
  t.step(520);  // small heart
  TEST_ASSERT_EQUAL_HEX32(0, d.pixels[ledIndex(5, 10)]);
  TEST_ASSERT_EQUAL_HEX32(0xFF0000, d.pixels[ledIndex(5, 8)]);
  TEST_ASSERT_EQUAL(4 * (520 + 300), runUntil(t, 521, 9000));
  TEST_ASSERT_EQUAL(8, d.shows);
  TEST_ASSERT_EQUAL(0, gif.frames);

  TestRunner noGif(d, [] { return 0u; }, nullptr);  // no decoder at all behaves the same
  noGif.start(Test::Gif, 0);
  TEST_ASSERT_EQUAL(4 * (520 + 300), runUntil(noGif, 0, 9000));
}

void test_start_replaces_running_test() {
  FakeDisplay d;
  TestRunner t(d, [] { return 0xFFFFFFu; }, nullptr);
  t.start(Test::Leds, 0);
  runUntil(t, 0, 100);
  t.start(Test::Words, 100);
  TEST_ASSERT_EQUAL(int(Test::Words), int(t.current()));
  TEST_ASSERT_TRUE(t.step(100));
  TEST_ASSERT_EQUAL(2, d.lit());  // only "IT"; the LED trail is gone
  TEST_ASSERT_EQUAL(100 + 24 * 420, runUntil(t, 101, 20000));
}

void test_stop_ends_it() {
  FakeDisplay d;
  TestRunner t(d, [] { return 0xFFFFFFu; }, nullptr);
  TEST_ASSERT_TRUE(t.step(0));  // nothing running: nothing to report
  t.start(Test::Words, 0);
  t.step(0);
  t.stop();
  TEST_ASSERT_EQUAL(int(Test::None), int(t.current()));
  TEST_ASSERT_FALSE(t.step(10));
  TEST_ASSERT_TRUE(t.step(11));
  t.stop();  // stopping when nothing runs reports nothing
  TEST_ASSERT_TRUE(t.step(12));
}

void test_runs_across_millis_wrap() {
  FakeDisplay d;
  TestRunner t(d, [] { return 0xFFFFFFu; }, nullptr);
  uint32_t start = 0xFFFFFF00u;
  t.start(Test::Words, start);
  long ended = -1;
  for (uint32_t i = 0; i <= 24 * 420 + 10 && ended < 0; i++)
    if (!t.step(start + i)) ended = i;
  TEST_ASSERT_EQUAL(24 * 420, ended);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_face_draws_once_per_change);
  RUN_TEST(test_force_keeps_colours);
  RUN_TEST(test_new_words_new_colours);
  RUN_TEST(test_blank_clears);
  RUN_TEST(test_leds_test_timing);
  RUN_TEST(test_words_test_order);
  RUN_TEST(test_gif_test_runs_4_seconds);
  RUN_TEST(test_gif_test_without_gif_beats);
  RUN_TEST(test_start_replaces_running_test);
  RUN_TEST(test_stop_ends_it);
  RUN_TEST(test_runs_across_millis_wrap);
  return UNITY_END();
}
