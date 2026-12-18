#pragma once

#include <WiFi.h>
#include <sys/time.h>
#include "HuzzahPower.h"
#include "HuzzahFeedback.h"
#include "HuzzahHistory.h"

#if MQTT_TLS
#include <NetworkClientSecure.h>
#ifdef MQTT_TLS_NAME
// ArduinoMqttClient passes MQTT_HOST to Client::connect. Route to that IP
// directly and use the certificate's DNS name for SNI and verification.
class MqttTlsClient : public NetworkClientSecure {
 public:
  using NetworkClientSecure::connect;
  int connect(const char* host, uint16_t port) override {
    IPAddress ip;
    if (!ip.fromString(host) || !MQTT_TLS_NAME[0]) return 0;
    return NetworkClientSecure::connect(ip, port, MQTT_TLS_NAME, MQTT_CA_CERT, nullptr, nullptr);
  }
};
MqttTlsClient network;
#else
NetworkClientSecure network;
#endif
#else
WiFiClient network;
#endif

HuzzahHistory refreshHistory;
inline history::Status loadHistory(uint32_t& utc) { return refreshHistory.load(utc); }

constexpr char kMemoryLabel[] = "Free heap bytes=";
inline int32_t freeMemory() { return ESP.getFreeHeap(); }
// The ESP32 dashboard reports battery voltage instead of die temperature.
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
  configureBoard();
  Wire.begin();
  Wire.setTimeOut(10);  // milliseconds
#if MQTT_TLS
  // A PEM trust anchor in the private header is required for this build.
  network.setCACert(MQTT_CA_CERT);
  network.setHandshakeTimeout(10);
#endif
}
