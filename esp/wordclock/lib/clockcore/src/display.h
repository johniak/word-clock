// What the clock needs from the LEDs. On the chip this is the NeoPixel strip.
#pragma once
#include <cstdint>
#include <functional>

namespace wc {

struct Display {  // only ever called from the loop task
  virtual void setPixel(int index, uint32_t rgb) = 0;  // 0xRRGGBB; an index outside the strip is ignored
  virtual void fill(uint32_t rgb) = 0;
  virtual void show() = 0;
  virtual void setBrightness(int percent) = 0;  // 5..100
  virtual ~Display() {}
};

constexpr int COLOR_COUNT = 8;
extern const uint32_t COLORS[COLOR_COUNT];  // the colours a word can get

using ColorPicker = std::function<uint32_t()>;

}  // namespace wc
