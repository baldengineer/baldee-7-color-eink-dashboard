#pragma once

#ifdef ARDUINO
#include <WiFi.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#endif

namespace radio {
inline void start(const char* ssid, const char* pass) {
  // Let the scheduler own retries. Do not rewrite credentials to NVS
  // each time the radio starts for a brief check-in.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.begin(ssid, pass);
}

inline bool ready(IPAddress* address = nullptr) {
  if (WiFi.status() != WL_CONNECTED) return false;
  const IPAddress ip = WiFi.localIP();
  if (address) *address = ip;
  return ip != IPAddress(0, 0, 0, 0);
}

inline bool powerDown() {
  return WiFi.mode(WIFI_OFF) && WiFi.getMode() == WIFI_OFF;
}
}  // namespace radio

namespace tapWake {
#if defined(ARDUINO_FEATHERS3NEO)
constexpr auto pin = GPIO_NUM_18;  // A1 on the FeatherS3 Neo
#else
constexpr auto pin = GPIO_NUM_25;  // A1 on the original HUZZAH32
#endif
inline bool begin() {
  // EXT0 leaves the pad in RTC mode even if the timer won the race.
  if (rtc_gpio_deinit(pin) != ESP_OK) return false;
  pinMode(pin, INPUT_PULLDOWN);
  // The IMU holds INT1 high until TAP_SRC is read. Level wake covers a
  // tap between sampling the pin in loop() and actually entering sleep.
  return gpio_wakeup_enable(pin, GPIO_INTR_HIGH_LEVEL) == ESP_OK;
}
inline bool asserted() { return digitalRead(pin) == HIGH; }
}  // namespace tapWake

// Explicit light sleep preserves the gesture, graph and scheduler state.
// ESP Timer (the source of millis) accounts for elapsed time on wake.
class ProcessorPower {
 public:
  void begin() {
#if defined(ARDUINO_FEATHERS3NEO)
    pinMode(VBUS_SENSE, INPUT);
#endif
    enabled = true;
  }
  bool available() const { return enabled; }
  bool canSleep() const {
#if defined(ARDUINO_FEATHERS3NEO)
    // Native USB Serial/JTAG loses its clock even in manual light sleep.
    return enabled && digitalRead(VBUS_SENSE) == LOW;
#else
    return enabled;
#endif
  }

  // Returns only when arming fails or sleep is rejected. Do not force a
  // reset if the IMU latches a tap between checking the pin and sleeping.
  void tryDeepSleep(uint32_t ms, bool listen) {
    if (!canSleep() || WiFi.getMode() != WIFI_OFF || (listen && tapWake::asserted()) ||
        esp_sleep_enable_timer_wakeup(uint64_t(ms) * 1000) != ESP_OK) return;
    if (listen && (rtc_gpio_pullup_dis(tapWake::pin) != ESP_OK ||
                   rtc_gpio_pulldown_en(tapWake::pin) != ESP_OK ||
                   esp_sleep_enable_ext0_wakeup(tapWake::pin, 1) != ESP_OK)) return;
    esp_deep_sleep_try_to_start();
    if (listen) {
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);
      tapWake::begin();
    }
  }

  void sleepFor(uint32_t ms, bool listen = false) {
    if (!ms) return;
    if (listen && tapWake::asserted()) return;
    // Do not suspend active network sessions, or sleep for the short
    // BUSY callback. A rejected sleep must not turn into a busy loop.
    if (ms >= 10 && canSleep() && WiFi.getMode() == WIFI_OFF &&
        esp_sleep_enable_timer_wakeup(uint64_t(ms) * 1000) == ESP_OK &&
        (!listen || esp_sleep_enable_gpio_wakeup() == ESP_OK)) {
      const auto result = esp_light_sleep_start();
      if (listen) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
      if (result == ESP_OK || (listen && tapWake::asserted())) return;
    }
    // Never block through the next tap on an active radio or sleep error.
    delay(listen && ms > 40 ? 40 : ms);
  }

 private:
  bool enabled = false;
};
