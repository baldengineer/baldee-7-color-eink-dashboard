#pragma once

#include <stdint.h>
#ifdef ARDUINO
#include <Arduino_LED_Matrix.h>
#include <FspTimer.h>
#include <sync.h>
#endif

class TapFeedback {
 public:
  enum class Cue { Ready, Wait };

  bool begin(bool continuousScan = false) {
    if (ready) return true;
    // The core 1.6.0 matrix library starts a private 10 kHz timer in
    // begin() and never stops it. Use the public pin drivers with one
    // pausable timer. Continuous scanning is only for bench comparisons.
    matrix.off(0);
    uint8_t type;
    const int8_t channel = FspTimer::get_available_timer(type);
    if (channel < 0) return false;
    continuous = continuousScan;
    if (!timer.begin(TIMER_MODE_PERIODIC, type, channel, 10000.0f, 50.0f, scan, this) ||
        !timer.setup_overflow_irq() || !timer.open() ||
        !(continuous ? timer.start() : timer.stop())) {
      timer.end();
      return false;
    }
    ready = true;
    return true;
  }

  bool active() const { return halfPeriodMs != 0; }

  void blink(Cue cue) {
    if (!ready) return;
    // Restart an existing cue without opening another timer or IRQ.
#ifdef ARDUINO
    synchronized
#endif
    {
      const bool running = continuous || active();
      started = millis();
      halfPeriodMs = cue == Cue::Ready ? 250 : 100;
      if (!running && !timer.start()) halfPeriodMs = 0;
    }
  }

 private:
  ArduinoLEDMatrix matrix;
  FspTimer timer;
  bool ready = false, continuous = false;
  volatile uint32_t started = 0;
  volatile uint16_t halfPeriodMs = 0;
  uint8_t led = 0;

  static void scan(timer_callback_args_t* args) {
    static_cast<TapFeedback*>(const_cast<void*>(args->p_context))->tick();
  }

  void tick() {
    const uint32_t elapsed = millis() - started;
    const uint16_t half = halfPeriodMs;
    if (!half || elapsed >= 1000) {
      // Release all pins before stopping, even during a blocking redraw.
      matrix.off(0);
      halfPeriodMs = 0;
      if (!continuous) timer.stop();
    } else if ((elapsed / half) % 2 == 0) {
      matrix.on(led);
      if (++led == NUM_LEDS) led = 0;
    } else {
      matrix.off(0);
    }
  }
};
