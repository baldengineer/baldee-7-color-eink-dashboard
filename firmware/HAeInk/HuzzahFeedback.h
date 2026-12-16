#pragma once

#include <atomic>
#ifdef ARDUINO
#include <esp_timer.h>
#endif

// The timer task owns the LED, including during a blocking panel update.
// Coalesce missed ticks across light sleep and use elapsed time for phase.
class TapFeedback {
 public:
  enum class Cue { None, Ready, Wait };

  bool begin(bool) {
    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BUILTIN, LOW);
    esp_timer_create_args_t args{};
    args.callback = [](void* arg) { static_cast<TapFeedback*>(arg)->tick(); };
    args.arg = this;
    args.name = "tap";
    args.skip_unhandled_events = true;
    return esp_timer_create(&args, &timer) == ESP_OK &&
           esp_timer_start_periodic(timer, 50000) == ESP_OK;
  }

  void blink(Cue cue) { pending.store(cue); }
  bool active() const { return pending.load() != Cue::None || playing.load(); }

 private:
  esp_timer_handle_t timer{};
  std::atomic<Cue> pending{Cue::None};
  std::atomic<bool> playing{false};
  uint32_t started = 0, halfPeriod = 0;

  void tick() {
    if (pending.load() != Cue::None) {
      playing.store(true);
      const Cue cue = pending.exchange(Cue::None);
      started = millis();
      halfPeriod = cue == Cue::Ready ? 250 : 100;
    }
    if (!halfPeriod) return;
    const uint32_t elapsed = millis() - started;
    digitalWrite(LED_BUILTIN, elapsed < 1000 && (elapsed / halfPeriod) % 2 == 0 ? HIGH : LOW);
    if (elapsed >= 1000) {
      halfPeriod = 0;
      playing.store(false);
    }
  }
};
