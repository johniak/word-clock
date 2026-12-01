// The tests the web page can start: every LED, every word, the hourly animation.
// Each is a list of frames with a time to hold them, played from loop() without blocking it.
#pragma once
#include <cstdint>

#include "display.h"

namespace wc {

enum class Test { None, Leds, Words, Gif };

struct GifSource {  // only ever called from the loop task
  virtual bool available() = 0;
  virtual void restart() = 0;
  virtual int drawFrame(Display &display) = 0;  // draws and shows one frame; returns ms to hold it
  virtual ~GifSource() {}
};

class TestRunner {
 public:
  TestRunner(Display &display, ColorPicker pick, GifSource *gif);  // gif may be nullptr

  void start(Test test, uint32_t nowMs);  // replaces a running test
  void stop();
  Test current() const { return test_; }

  // Draws the next frame when it is due. Returns false once, when a test has just ended or was stopped.
  bool step(uint32_t nowMs);

 private:
  int drawFrame();  // draws frame_ of the current test; returns ms to hold it, or -1 when there is none left

  Display &display_;
  ColorPicker pick_;
  GifSource *gif_;
  Test test_ = Test::None;
  bool ended_ = false;
  bool gifFrames_ = false;  // the animation test plays the GIF (else the heart)
  uint32_t startMs_ = 0;
  uint32_t dueMs_ = 0;  // when the next frame is due, in ms since startMs_
  int frame_ = 0;
};

}  // namespace wc
