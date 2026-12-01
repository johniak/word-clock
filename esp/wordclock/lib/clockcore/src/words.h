// The letter grid: which LEDs make which word, and which words say a time.
// Plain C++, so the same code runs on the chip and in the tests on a computer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace wc {

constexpr int WIDTH = 12, HEIGHT = 11, NUM_LEDS = WIDTH * HEIGHT;

struct WordSpan {
  const char *word;
  uint8_t start, end;  // LED indexes along the strip, inclusive
};

constexpr int WORD_COUNT = 24;
extern const WordSpan WORDS_TO_LEDS[WORD_COUNT];

const WordSpan *findWord(const std::string &word);  // nullptr if unknown

// The words for a time, as the Raspberry Pi clock lists them (word_clock.py, words_for)
std::vector<std::string> wordsFor(int hour24, int minute);

// LED index of a grid position; (0, 0) is the top-left letter. -1 outside the face.
// The strip starts at the bottom-right and runs in a zigzag.
int ledIndex(int x, int y);

// Every word, top to bottom and left to right, the order the words test shows them in
std::vector<std::string> wordsInReadingOrder();

}  // namespace wc
