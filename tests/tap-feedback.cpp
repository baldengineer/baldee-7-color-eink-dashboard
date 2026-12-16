// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>

uint32_t now = 0;
uint32_t millis() { return now; }

constexpr unsigned NUM_LEDS = 96;
struct ArduinoLEDMatrix {
  static inline bool lit = false;
  static inline unsigned nextLed = 0;
  void on(size_t led) {
    assert(led == nextLed);
    nextLed = (nextLed + 1) % NUM_LEDS;
    lit = true;
  }
  void off(size_t) { lit = false; }
};

constexpr int TIMER_MODE_PERIODIC = 0;
struct timer_callback_args_t { const void* p_context; };

// Model the independent interrupt source, including a blocking loop().
struct FspTimer {
  static inline bool available = false, running = false, failStart = false;
  static inline unsigned opens = 0, starts = 0, callbacks = 0;
  static inline void (*callback)(timer_callback_args_t*) = nullptr;
  static inline timer_callback_args_t args{};
  static int8_t get_available_timer(uint8_t& type) {
    type = 1;
    return available ? 2 : -1;
  }
  bool begin(int mode, uint8_t type, uint8_t channel, float hz, float,
             void (*scan)(timer_callback_args_t*), void* context) {
    assert(mode == TIMER_MODE_PERIODIC && type == 1 && channel == 2 && hz == 10000);
    callback = scan;
    args.p_context = context;
    return true;
  }
  bool setup_overflow_irq() { return true; }
  bool open() { ++opens; return true; }
  bool start() {
    assert(!running);
    if (failStart) return false;
    ++starts;
    running = true;
    return true;
  }
  bool stop() { running = false; return true; }
  void end() { stop(); }

  static bool tick() {
    for (int i = 0; i < 10 && running; ++i) {
      ++callbacks;
      callback(&args);
    }
    ++now;
    return ArduinoLEDMatrix::lit;
  }
};

#include "../firmware/HAeInk/TapFeedback.h"

using Cue = TapFeedback::Cue;

void checkPattern(TapFeedback& feedback, Cue cue, unsigned blinks, unsigned halfPeriod) {
  const auto starts = FspTimer::starts;
  const bool restarting = feedback.active();
  feedback.blink(cue);
  assert(FspTimer::starts == starts + (restarting ? 0 : 1));
  assert(2 * blinks * halfPeriod == 1000);
  for (unsigned ms = 0; ms < 1000; ++ms) {
    assert(feedback.active() && FspTimer::running);
    assert(FspTimer::tick() == ((ms / halfPeriod) % 2 == 0));
  }
  assert(!FspTimer::tick() && !feedback.active() && !FspTimer::running);
  const auto calls = FspTimer::callbacks;
  for (int i = 0; i < 20000; ++i) assert(!FspTimer::tick());
  assert(FspTimer::callbacks == calls);
}

int main() {
  TapFeedback feedback;
  assert(!feedback.begin());
  feedback.blink(Cue::Ready);
  feedback.blink(Cue::Wait);
  assert(!feedback.active() && !FspTimer::running && !FspTimer::opens);

  FspTimer::available = true;
  assert(feedback.begin() && feedback.begin());
  assert(!FspTimer::running && !FspTimer::tick());
  FspTimer::failStart = true;
  feedback.blink(Cue::Ready);
  assert(!feedback.active() && !FspTimer::running);
  FspTimer::failStart = false;
  checkPattern(feedback, Cue::Ready, 2, 250);
  now = UINT32_MAX - 250;
  checkPattern(feedback, Cue::Wait, 5, 100);

  // Change cue in both a dark and an illuminated phase.
  feedback.blink(Cue::Wait);
  now += 720;
  assert(!FspTimer::tick());
  checkPattern(feedback, Cue::Ready, 2, 250);
  feedback.blink(Cue::Ready);
  now += 620;
  assert(FspTimer::tick());
  checkPattern(feedback, Cue::Wait, 5, 100);
  for (int i = 0; i < 100; ++i) checkPattern(feedback, Cue::Ready, 2, 250);
  assert(FspTimer::opens == 1);

  // A late ISR must turn off even a previously lit pixel immediately.
  feedback.blink(Cue::Wait);
  assert(FspTimer::tick());
  now += 20000;
  assert(!FspTimer::tick() && !FspTimer::running);

  TapFeedback baseline;
  ArduinoLEDMatrix::nextLed = 0;
  assert(baseline.begin(true) && FspTimer::running && !FspTimer::tick());
  baseline.blink(Cue::Ready);
  assert(FspTimer::tick());
  now += 1000;
  assert(!FspTimer::tick() && !baseline.active() && FspTimer::running);
  std::puts("Tap feedback tests passed");
}
