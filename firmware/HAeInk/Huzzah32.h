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

inline void beginBoard() {
  Serial.println("Adafruit HUZZAH32 / HA eInk dashboard");
  Wire.begin();
  Wire.setTimeOut(10);  // milliseconds
#if MQTT_TLS
  // A PEM trust anchor in the private header is required for this build.
  network.setCACert(MQTT_CA_CERT);
  network.setHandshakeTimeout(10);
#endif
}
