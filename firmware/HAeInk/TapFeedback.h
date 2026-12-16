#pragma once

#include <stdint.h>
#ifdef ARDUINO
#include <Arduino_LED_Matrix.h>
#endif

class TapFeedback {
 public:
  bool begin() {
    // The library retains the sequence pointer. Its timer ISR advances to
    // the blank frame even while MQTT or a panel refresh blocks loop().
    static constexpr uint32_t frames[][4] = {
        {0xffffffff, 0xffffffff, 0xffffffff, 200},
        {0, 0, 0, 0},
    };
    ready = matrix.begin();
    if (ready) matrix.loadSequence(frames);
    return ready;
  }

  void pulse() {
    // Recognized gestures are separated by more than the pulse duration.
    if (ready) matrix.play(false);
  }

 private:
  ArduinoLEDMatrix matrix;
  bool ready = false;
};
