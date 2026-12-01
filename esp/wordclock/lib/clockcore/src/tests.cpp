#include "tests.h"

#include <string>
#include <vector>

#include "words.h"

namespace wc {

namespace {

const uint32_t RED = 0xFF0000, GREEN = 0x00FF00, BLUE = 0x0000FF;

const int LED_STEP_MS = 16;
const int FILL_MS = 550;
// The whole face lit at once: keep each LED dim. 132 LEDs at full white would draw several amps,
// far more than the ~20 LEDs the time lights, and more than a USB-powered board can give.
const uint32_t FILLS[] = {0x260000, 0x002600, 0x000026, 0x262626};  // 15% of full
const int FILL_COUNT = 4;
const int WORD_MS = 420;
const uint32_t GIF_MS = 4000;
const int HEART_BEATS = 8;
const int HEART_BIG_MS = 520, HEART_SMALL_MS = 300;

const char *const HEART_BIG[HEIGHT] = {
    "............", "..##....##..", ".####..####.", "############", "############", "############",
    ".##########.", "..########..", "...######...", "....####....", ".....##.....",
};
const char *const HEART_SMALL[HEIGHT] = {
    "............", "............", "...##..##...", "..########..", "..########..", "..########..",
    "...######...", "....####....", ".....##.....", "............", "............",
};

void drawBitmap(Display &display, const char *const rows[HEIGHT]) {
  display.fill(0);
  for (int y = 0; y < HEIGHT; y++)
    for (int x = 0; x < WIDTH; x++)
      if (rows[y][x] == '#') display.setPixel(ledIndex(x, y), RED);
  display.show();
}

}  // namespace

TestRunner::TestRunner(Display &display, ColorPicker pick, GifSource *gif)
    : display_(display), pick_(std::move(pick)), gif_(gif) {}

void TestRunner::start(Test test, uint32_t nowMs) {
  test_ = test;
  ended_ = false;
  startMs_ = nowMs;
  dueMs_ = 0;
  frame_ = 0;
  gifFrames_ = test == Test::Gif && gif_ && gif_->available();
  if (gifFrames_) gif_->restart();
}

void TestRunner::stop() {
  if (test_ == Test::None) return;
  test_ = Test::None;
  ended_ = true;
}

bool TestRunner::step(uint32_t nowMs) {
  if (ended_) {
    ended_ = false;
    return false;
  }
  if (test_ == Test::None) return true;
  if (uint32_t(nowMs - startMs_) < dueMs_) return true;

  int hold = drawFrame();
  if (hold < 0) {
    test_ = Test::None;
    return false;
  }
  frame_++;
  dueMs_ += hold;
  return true;
}

int TestRunner::drawFrame() {
  switch (test_) {
    case Test::Leds: {
      if (frame_ < NUM_LEDS) {
        static const uint32_t rowColors[] = {RED, GREEN, BLUE};
        if (frame_ == 0) display_.fill(0);
        display_.setPixel(frame_, rowColors[(frame_ / WIDTH) % 3]);
        if (frame_ >= WIDTH) display_.setPixel(frame_ - WIDTH, 0);
        display_.show();
        return LED_STEP_MS;
      }
      int fill = frame_ - NUM_LEDS;
      if (fill >= FILL_COUNT) return -1;
      display_.fill(FILLS[fill]);
      display_.show();
      return FILL_MS;
    }
    case Test::Words: {
      if (frame_ >= WORD_COUNT) return -1;
      static const std::vector<std::string> order = wordsInReadingOrder();
      const WordSpan *span = findWord(order[frame_]);
      uint32_t color = pick_();
      display_.fill(0);
      for (int i = span->start; i <= span->end; i++) display_.setPixel(i, color);
      display_.show();
      return WORD_MS;
    }
    case Test::Gif: {
      if (gifFrames_) {
        if (dueMs_ >= GIF_MS) return -1;
        int hold = gif_->drawFrame(display_);
        return hold < 1 ? 1 : hold;
      }
      if (frame_ >= HEART_BEATS) return -1;  // no GIF: a beating heart instead
      bool big = frame_ % 2 == 0;
      drawBitmap(display_, big ? HEART_BIG : HEART_SMALL);
      return big ? HEART_BIG_MS : HEART_SMALL_MS;
    }
    case Test::None:
      break;
  }
  return -1;
}

}  // namespace wc
