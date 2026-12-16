#pragma once

#include <WiFi.h>
#include <sys/time.h>
#include "HuzzahPower.h"
#include "HuzzahFeedback.h"
#include "HuzzahHistory.h"

// Original Adafruit HUZZAH32 (#3405), esp32:esp32:featheresp32.
// SPI and Wire use the variant's labelled header pins.
constexpr uint8_t kCS = 33, kDC = 27, kReset = 32, kBusy = 14;
static_assert(MOSI == 18 && SCK == 5 && SDA == 23 && SCL == 22 && LED_BUILTIN == 13,
              "Check HUZZAH32 pin assignments for this board definition");

#if MQTT_TLS
#include <NetworkClientSecure.h>
NetworkClientSecure network;
#else
WiFiClient network;
#endif

HuzzahHistory refreshHistory;
inline history::Status loadHistory(uint32_t& utc) { return refreshHistory.load(utc); }

constexpr char kMemoryLabel[] = "Free heap bytes=";
inline int32_t freeMemory() { return ESP.getFreeHeap(); }
// No calibrated die temperature. Diagnostics omits this field on HUZZAH32.
inline bool readMcuTemperature(float&) { return false; }

// CS and RST are RTC-capable pins. Keep the hibernating panel deselected
// through deep sleep and restore the high levels before releasing the pads.
inline void releasePanelPins() {
  for (auto pin : {gpio_num_t(kCS), gpio_num_t(kReset)}) {
    gpio_set_level(pin, 1);
    pinMode(pin, OUTPUT);
    rtc_gpio_hold_dis(pin);
  }
}

inline bool holdPanelPins() {
  return rtc_gpio_hold_en(gpio_num_t(kCS)) == ESP_OK &&
         rtc_gpio_hold_en(gpio_num_t(kReset)) == ESP_OK;
}

inline uint64_t rtcMillis() {
  timeval t{};
  if (gettimeofday(&t, nullptr) != 0 || t.tv_sec < 0) return 0;
  return uint64_t(t.tv_sec) * 1000 + t.tv_usec / 1000;
}

inline void beginBoard() {
  releasePanelPins();
  Serial.println("Adafruit HUZZAH32 / HA eInk dashboard");
  Wire.begin();
  Wire.setTimeOut(10);  // milliseconds
#if MQTT_TLS
  // A PEM trust anchor in the private header is required for this build.
  network.setCACert(MQTT_CA_CERT);
  network.setHandshakeTimeout(10);
#endif
}
