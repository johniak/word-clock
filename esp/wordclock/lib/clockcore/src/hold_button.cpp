#include "hold_button.h"

namespace wc {

bool HoldButton::update(bool pressed, uint32_t nowMs) {
  if (!pressed) {
    down_ = fired_ = false;
    return false;
  }
  if (!down_) {
    down_ = true;
    downSinceMs_ = nowMs;
  }
  if (fired_ || uint32_t(nowMs - downSinceMs_) < HOLD_MS) return false;
  fired_ = true;
  return true;
}

}  // namespace wc
