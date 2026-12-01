#include "face.h"

#include "words.h"

namespace wc {

const uint32_t COLORS[COLOR_COUNT] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00,
                                      0xFF00FF, 0x00FFFF, 0xFFFFFF, 0xA52A2A};

Face::Face(Display &display, ColorPicker pick) : display_(display), pick_(std::move(pick)) {}

void Face::show(int hour24, int minute, bool force) {
  std::vector<std::string> now = wordsFor(hour24, minute);
  bool same = now.size() == words_.size();
  for (size_t i = 0; same && i < now.size(); i++) same = now[i] == words_[i].word;
  if (same && drawn_ && !force) return;

  if (!same) {
    words_.clear();
    for (const auto &word : now) words_.push_back({word, pick_()});
  }
  display_.fill(0);
  for (const auto &w : words_) {
    const WordSpan *span = findWord(w.word);
    for (int i = span->start; i <= span->end; i++) display_.setPixel(i, w.rgb);
  }
  display_.show();
  drawn_ = true;
}

void Face::blank() {
  if (!drawn_ && words_.empty()) return;
  words_.clear();
  drawn_ = false;
  display_.fill(0);
  display_.show();
}

}  // namespace wc
