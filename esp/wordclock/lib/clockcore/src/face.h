// The time, written in words on the LEDs.
#pragma once
#include <string>
#include <vector>

#include "display.h"

namespace wc {

struct FaceWord {
  std::string word;
  uint32_t rgb;
};

class Face {
 public:
  Face(Display &display, ColorPicker pick);

  // Draws only when the words change or `force` is set. Words get new colours only when they change,
  // so a forced redraw (after a test, a brightness change) shows the same face again.
  void show(int hour24, int minute, bool force);
  void blank();  // LEDs off, until the next show()

  const std::vector<FaceWord> &words() const { return words_; }  // what the LEDs show

 private:
  Display &display_;
  ColorPicker pick_;
  std::vector<FaceWord> words_;
  bool drawn_ = false;  // false until something of ours is on the LEDs
};

}  // namespace wc
