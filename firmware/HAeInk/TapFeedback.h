#pragma once

#include <stdint.h>
#ifdef ARDUINO
#include <Arduino_LED_Matrix.h>
#include <sync.h>
#endif

class TapFeedback {
 public:
  enum class Cue { Ready, Wait };

  bool begin() {
    ready = matrix.begin();
    return ready;
  }

  void blink(Cue cue) {
    if (!ready) return;
    // The red-only matrix uses the same brightness and 50% duty cycle
    // for both one-second cues. The library retains the sequence pointer.
    static constexpr uint32_t on = UINT32_MAX;
    static constexpr uint32_t slow[][4] = {
        {on, on, on, 250}, {0, 0, 0, 250},
        {on, on, on, 250}, {0, 0, 0, 250},
        {0, 0, 0, 0},
    };
    static constexpr uint32_t fast[][4] = {
        {on, on, on, 100}, {0, 0, 0, 100},
        {on, on, on, 100}, {0, 0, 0, 100},
        {on, on, on, 100}, {0, 0, 0, 100},
        {on, on, on, 100}, {0, 0, 0, 100},
        {on, on, on, 100}, {0, 0, 0, 100},
        {0, 0, 0, 0},
    };
    // A second gesture can arrive mid-blink. Atomically replace the
    // sequence and restart it. The timer ISR clears it even during a draw.
#ifdef ARDUINO
    synchronized
#endif
    {
      if (cue == Cue::Ready) matrix.loadSequence(slow);
      else matrix.loadSequence(fast);
      matrix.play(false);
    }
  }

 private:
  ArduinoLEDMatrix matrix;
  bool ready = false;
};
