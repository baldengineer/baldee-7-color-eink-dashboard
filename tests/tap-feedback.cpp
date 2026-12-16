// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>

// Model the matrix library's one-shot playback and independent timer tick.
class ArduinoLEDMatrix {
 public:
  static inline bool available = true;
  static inline uint32_t now = 0, started = 0;
  static inline unsigned plays = 0;
  static inline const uint32_t (*frames)[4] = nullptr;
  static inline size_t frame = 0, count = 0;

  int begin() { return available; }
  template<size_t N>
  void loadSequence(const uint32_t (&sequence)[N][4]) {
    frames = sequence;
    frame = 0;
    count = N;
  }
  void play(bool loop) {
    assert(frames && !loop && !frame);
    ++plays;
    started = now;
  }
  static bool advance(uint32_t ms) {
    now += ms;
    if (!frames) return false;
    // The installed matrix ISR advances on elapsed > interval.
    while (frames[frame][3] && now - started > frames[frame][3]) {
      started += frames[frame][3] + 1;
      ++frame;
      assert(frame < count);
    }
    const uint32_t pixels = frames[frame][0];
    assert(pixels == 0 || pixels == UINT32_MAX);
    assert(frames[frame][1] == pixels && frames[frame][2] == pixels);
    return pixels != 0;
  }
};

#include "../firmware/HAeInk/TapFeedback.h"

using Matrix = ArduinoLEDMatrix;
using Cue = TapFeedback::Cue;

void checkPattern(TapFeedback& feedback, Cue cue, unsigned blinks, unsigned halfPeriod) {
  const auto plays = Matrix::plays;
  feedback.blink(cue);
  assert(Matrix::plays == plays + 1);
  assert(Matrix::count == 2 * blinks + 1);
  for (unsigned i = 0; i < blinks; ++i) {
    assert(Matrix::advance(0));
    assert(Matrix::advance(halfPeriod));
    assert(!Matrix::advance(1));
    assert(!Matrix::advance(halfPeriod));
    Matrix::advance(1);
  }
  assert(Matrix::frame == Matrix::count - 1);
  assert(2 * blinks * halfPeriod == 1000);
  assert(!Matrix::advance(0) && !Matrix::advance(20000));
}

int main() {
  TapFeedback feedback;
  Matrix::available = false;
  assert(!feedback.begin());
  feedback.blink(Cue::Ready);
  feedback.blink(Cue::Wait);
  assert(Matrix::plays == 0 && !Matrix::advance(0));

  Matrix::available = true;
  assert(feedback.begin());
  assert(Matrix::plays == 0 && !Matrix::advance(1000));
  checkPattern(feedback, Cue::Ready, 2, 250);
  Matrix::now = UINT32_MAX - 250;
  checkPattern(feedback, Cue::Wait, 5, 100);

  // A newly recognized gesture restarts the sequence even mid-blink.
  feedback.blink(Cue::Wait);
  assert(!Matrix::advance(720));
  checkPattern(feedback, Cue::Ready, 2, 250);
  feedback.blink(Cue::Ready);
  assert(Matrix::advance(620));
  checkPattern(feedback, Cue::Wait, 5, 100);
  feedback.blink(Cue::Wait);
  assert(!Matrix::advance(20000));  // no loop() during a blocking redraw
  std::puts("Tap feedback tests passed");
}
