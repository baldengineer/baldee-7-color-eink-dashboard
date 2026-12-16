#pragma once

#ifdef ARDUINO
#include <WiFi.h>
#include <esp_sleep.h>
#endif

namespace radio {
inline void start(const char* ssid, const char* pass) {
  // Let the scheduler own retries. Do not rewrite credentials to NVS
  // each time the radio starts for a brief check-in.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.begin(ssid, pass);
}

inline bool ready() {
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

inline bool powerDown() {
  return WiFi.mode(WIFI_OFF) && WiFi.getMode() == WIFI_OFF;
}
}  // namespace radio

// Explicit light sleep preserves the gesture, graph and scheduler state.
// ESP Timer (the source of millis) accounts for elapsed time on wake.
class ProcessorPower {
 public:
  void begin() { enabled = true; }
  bool available() const { return enabled; }

  void sleepFor(uint32_t ms) {
    if (!ms) return;
    // Do not suspend active network sessions, or sleep for the short
    // BUSY callback. A rejected sleep must not turn into a busy loop.
    if (enabled && ms >= 10 && WiFi.getMode() == WIFI_OFF &&
        esp_sleep_enable_timer_wakeup(uint64_t(ms) * 1000) == ESP_OK &&
        esp_light_sleep_start() == ESP_OK) return;
    delay(ms);
  }

 private:
  bool enabled = false;
};
