// Stand-ins for the chip, used by the native tests and by the simulator.
#pragma once
#include <cstdint>
#include <vector>

#include "display.h"
#include "tests.h"
#include "words.h"

struct FakeDisplay : wc::Display {
  std::vector<uint32_t> pixels = std::vector<uint32_t>(wc::NUM_LEDS, 0);
  int shows = 0;
  int brightness = 0;

  void setPixel(int index, uint32_t rgb) override {
    if (index >= 0 && index < wc::NUM_LEDS) pixels[index] = rgb;
  }
  void fill(uint32_t rgb) override { pixels.assign(wc::NUM_LEDS, rgb); }
  void show() override { shows++; }
  void setBrightness(int percent) override { brightness = percent; }

  int lit() const {
    int n = 0;
    for (uint32_t p : pixels) n += p != 0;
    return n;
  }
};

struct FakeGif : wc::GifSource {
  bool present = true;
  int holdMs = 100;
  int restarts = 0;
  int frames = 0;

  bool available() override { return present; }
  void restart() override { restarts++; }
  int drawFrame(wc::Display &d) override {
    d.fill(0x101010 + frames);
    d.show();
    frames++;
    return holdMs;
  }
};
