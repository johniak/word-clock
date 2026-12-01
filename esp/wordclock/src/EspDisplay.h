// The LED strip.
#pragma once
#include <Adafruit_NeoPixel.h>

#include "display.h"

class EspDisplay : public wc::Display {
 public:
  explicit EspDisplay(int16_t pin);
  void begin();

  void setPixel(int index, uint32_t rgb) override;
  void fill(uint32_t rgb) override;
  void show() override;
  void setBrightness(int percent) override;

 private:
  Adafruit_NeoPixel pixels_;
};
