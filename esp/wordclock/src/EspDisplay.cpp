#include "EspDisplay.h"

#include "words.h"

EspDisplay::EspDisplay(int16_t pin) : pixels_(wc::NUM_LEDS, pin, NEO_GRB + NEO_KHZ800) {}

void EspDisplay::begin() {
  pixels_.begin();
  pixels_.show();  // all off
}

void EspDisplay::setPixel(int index, uint32_t rgb) {
  if (index >= 0 && index < wc::NUM_LEDS) pixels_.setPixelColor(index, rgb);
}

void EspDisplay::fill(uint32_t rgb) { pixels_.fill(rgb, 0, wc::NUM_LEDS); }

void EspDisplay::show() { pixels_.show(); }

// The library rescales what is already in its buffer, which loses detail; the app redraws after every change.
void EspDisplay::setBrightness(int percent) { pixels_.setBrightness(uint8_t(percent * 255 / 100)); }
