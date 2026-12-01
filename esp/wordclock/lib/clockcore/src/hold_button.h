// A button that does something only when it is held down for a while, so a knock or a short press
// does nothing. Used for BOOT: held 3 s, the clock forgets its Wi-Fi and opens its setup network.
#pragma once
#include <cstdint>

namespace wc {

class HoldButton {
 public:
  static constexpr uint32_t HOLD_MS = 3000;

  // Call often with the button's state. True once per press, when it has been held HOLD_MS; it has to be
  // let go before it can fire again.
  bool update(bool pressed, uint32_t nowMs);

 private:
  bool down_ = false, fired_ = false;
  uint32_t downSinceMs_ = 0;
};

}  // namespace wc
