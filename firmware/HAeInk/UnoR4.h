#pragma once

#include <WiFiS3.h>
#include "ProcessorPower.h"
#include "RadioPower.h"
#include "McuTemperature.h"
#include "TapFeedback.h"
#include "RefreshFlash.h"

constexpr uint8_t kCS = 10, kDC = 9, kReset = 8, kBusy = 7;
#if MQTT_TLS
WiFiSSLClient network;
#else
WiFiClient network;
#endif

RefreshFlash dataFlash;
history::Log<RefreshFlash> refreshHistory(dataFlash);

inline history::Status loadHistory(uint32_t& utc) {
  return dataFlash.begin() ? refreshHistory.load(utc) : history::Status::Error;
}

// On the Renesas core the heap grows upward and the main stack downward.
// This is a point-in-time gap, not a stack high-water mark.
extern "C" void* _sbrk(int);
inline int32_t freeMemory() {
  return int32_t(__get_MSP() - uintptr_t(_sbrk(0)));
}
constexpr char kMemoryLabel[] = "Stack/heap gap bytes=";

inline void beginBoard() {
  Serial.println("Uno R4 WiFi / HA eInk dashboard");
  Serial.println(power::continuousScan ? "Continuous matrix scan" : "Matrix scan during cues");
  Serial.print("Wi-Fi bridge firmware: ");
  Serial.println(WiFi.firmwareVersion());
  Wire1.begin();  // the Uno R4 WiFi's 3.3 V Qwiic connector
  Wire1.setWireTimeout(10000);
}
