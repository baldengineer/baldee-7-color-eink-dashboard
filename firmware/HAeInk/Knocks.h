#pragma once

#include <stdint.h>

enum class Gesture { None, Double, Triple };

// Group discrete IMU events, ignoring the frame ringing after a knock.
// Wait for silence even after the third tap, so a longer burst is ignored.
class Knocks {
 public:
  static constexpr uint32_t debounceMs = 110, gapMs = 450;

  Gesture update(uint32_t now, bool tap) {
    const uint32_t elapsed = now - last;
    Gesture result = Gesture::None;
    if (count && elapsed > gapMs) {
      if (count == 2) result = Gesture::Double;
      if (count == 3) result = Gesture::Triple;
      count = 0;
    }
    if (tap && (!count || elapsed >= debounceMs)) {
      last = now;
      if (count < 4) ++count;
    }
    return result;
  }

  void reset() { count = 0; }
  bool active() const { return count != 0; }

 private:
  uint32_t last = 0;
  uint8_t count = 0;
};
