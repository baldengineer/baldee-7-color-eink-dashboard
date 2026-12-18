#pragma once

#ifdef ARDUINO
#include <ESP8266WiFi.h>
#include <Ticker.h>
#endif
#include "Huzzah8266History.h"

// Both Adafruit ESP8266 HUZZAH boards use esp8266:esp8266:huzzah.
// CS must boot high, DC low. GxEPD2 reclaims MISO as BUSY after SPI.begin().
constexpr uint8_t kCS = 2, kDC = 15, kReset = 16, kBusy = 12;
static_assert(MOSI == 13 && SCK == 14 && MISO == kBusy && SDA == 4 && SCL == 5 &&
              LED_BUILTIN == 0, "Select Adafruit Feather HUZZAH ESP8266");

#if MQTT_TLS
#include <WiFiClientSecureBearSSL.h>
BearSSL::WiFiClientSecure network;
#else
WiFiClient network;
#endif

Huzzah8266History refreshHistory;
inline history::Status loadHistory(uint32_t& utc) { return refreshHistory.load(utc); }
constexpr char kMemoryLabel[] = "Free heap bytes=";
inline int32_t freeMemory() { return ESP.getFreeHeap(); }
inline bool readMcuTemperature(float&) { return false; }

namespace radio {
inline void start(const char* ssid, const char* pass) {
  // Entering station mode also closes forced modem sleep in core 3.1.2.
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
  return WiFi.forceSleepBegin() && WiFi.getMode() == WIFI_OFF;
}
}  // namespace radio

// Keep the scheduler and sensors live. GPIO16 drives the panel reset, so
// it cannot also reset the ESP8266 for a timer wake from deep sleep.
class ProcessorPower {
 public:
  void begin() {}
  bool available() const { return false; }
  void sleepFor(uint32_t ms) { delay(ms); }  // yield to the SDK even on a zero wait
};

class TapFeedback {
 public:
  enum class Cue { Ready, Wait };

  bool begin(bool) {
    // The breakout's FLASH button also pulls the active-low LED pin low.
    digitalWrite(LED_BUILTIN, HIGH);
    pinMode(LED_BUILTIN, OUTPUT_OPEN_DRAIN);
    return true;
  }

  void blink(Cue cue) {
    timer.detach();
    started = millis();
    halfPeriod = cue == Cue::Ready ? 250 : 100;
    digitalWrite(LED_BUILTIN, LOW);
    timer.attach_ms(50, [this]() {
      const uint32_t elapsed = millis() - started;
      const bool on = elapsed < 1000 && (elapsed / halfPeriod) % 2 == 0;
      digitalWrite(LED_BUILTIN, on ? LOW : HIGH);
      if (elapsed >= 1000) timer.detach();
    });
  }

 private:
  Ticker timer;
  uint32_t started = 0, halfPeriod = 0;
};

inline void beginBoard() {
  for (auto pin : {kCS, kReset}) {
    digitalWrite(pin, HIGH);
    pinMode(pin, OUTPUT);
  }
  Serial.println("Adafruit HUZZAH ESP8266 / HA eInk dashboard");
  Wire.begin(SDA, SCL);
  Wire.setClockStretchLimit(10000);  // microseconds
#if MQTT_TLS
  // BearSSL keeps a pointer to the trust anchors across reconnects.
  static BearSSL::X509List anchors(MQTT_CA_CERT);
  network.setTrustAnchors(&anchors);
#endif
}
