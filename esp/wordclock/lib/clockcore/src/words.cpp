#include "words.h"

#include <algorithm>

namespace wc {

const WordSpan WORDS_TO_LEDS[WORD_COUNT] = {
    {"HOUR_1", 20, 22},    {"HOUR_2", 45, 47},   {"HOUR_3", 15, 19},      {"HOUR_4", 67, 70},
    {"HOUR_5", 40, 43},    {"HOUR_6", 12, 14},   {"HOUR_7", 55, 59},      {"HOUR_8", 31, 35},
    {"HOUR_9", 36, 39},    {"HOUR_10", 9, 11},   {"HOUR_11", 24, 29},     {"HOUR_12", 48, 53},
    {"OCLOCK", 0, 5},      {"PAST", 60, 63},     {"TO", 63, 64},          {"MINUTES", 77, 83},
    {"THIRTY", 84, 89},    {"TWENTY", 102, 107}, {"TWENTYFIVE", 98, 107}, {"FIVE", 98, 101},
    {"TEN", 91, 93},       {"FIFTEEN", 110, 116}, {"IS", 127, 128},       {"IT", 130, 131}};

const WordSpan *findWord(const std::string &word) {
  for (const auto &span : WORDS_TO_LEDS)
    if (word == span.word) return &span;
  return nullptr;
}

static const char *minutesWord(int minute) {
  static const char *const names[] = {"OCLOCK", "FIVE", "TEN", "FIFTEEN", "TWENTY", "TWENTYFIVE", "THIRTY",
                                      "TWENTYFIVE", "TWENTY", "FIFTEEN", "TEN", "FIVE"};
  return names[minute / 5];
}

std::vector<std::string> wordsFor(int hour24, int minute) {
  int hour = hour24 % 12 == 0 ? 12 : hour24 % 12;
  std::vector<std::string> words = {"IT", "IS"};
  if (minute < 5) {
    words.push_back("OCLOCK");
  } else {
    words.push_back(minutesWord(minute));
    words.push_back("MINUTES");
    if (minute < 35) {
      words.push_back("PAST");
    } else {
      words.push_back("TO");
      hour = hour % 12 + 1;
    }
  }
  words.push_back("HOUR_" + std::to_string(hour));
  return words;
}

int ledIndex(int x, int y) {
  if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return -1;
  if (y % 2 == 0) return NUM_LEDS - y * WIDTH - (x + 1);
  return NUM_LEDS - (y + 1) * WIDTH + x;
}

// Column of an LED, counted from the left. Rows alternate direction along the strip.
static int columnOf(int led) {
  int band = led / WIDTH;
  return band % 2 == 0 ? WIDTH - 1 - led % WIDTH : led % WIDTH;
}

std::vector<std::string> wordsInReadingOrder() {
  std::vector<const WordSpan *> spans;
  for (const auto &span : WORDS_TO_LEDS) spans.push_back(&span);
  auto position = [](const WordSpan *s) {
    int row = HEIGHT - 1 - s->end / WIDTH;
    return row * WIDTH + std::min(columnOf(s->start), columnOf(s->end));
  };
  // Stable: words that start on the same letter (TWENTY, TWENTYFIVE) keep the table's order
  std::stable_sort(spans.begin(), spans.end(),
                   [&](const WordSpan *a, const WordSpan *b) { return position(a) < position(b); });
  std::vector<std::string> words;
  for (const auto *s : spans) words.push_back(s->word);
  return words;
}

}  // namespace wc
