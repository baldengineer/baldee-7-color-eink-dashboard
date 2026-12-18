#pragma once

#include <stdint.h>

#if defined(ARDUINO_FEATHER_ESP32) || defined(ARDUINO_FEATHERS3NEO)
#define HA_EINK_ESP32 1
#else
#define HA_EINK_ESP32 0
#endif

#ifndef HA_EINK_OTA
#define HA_EINK_OTA 0
#endif
#if HA_EINK_OTA && !defined(ARDUINO_FEATHERS3NEO)
#error "OTA is supported only on the UM FeatherS3 Neo"
#endif

// Bench settings. Change 60 to 900 for quarter-hour deployment.
// These can also be set with compiler.cpp.extra_flags=-D...
#ifndef HA_EINK_UPDATE_SECONDS
#define HA_EINK_UPDATE_SECONDS 60
#endif
#ifndef HA_EINK_ALWAYS_AWAKE
#define HA_EINK_ALWAYS_AWAKE 0
#endif
// ESP32 Feathers only. Set to 0 for a four-wire Qwiic cable without INT1.
#ifndef HA_EINK_USE_INT1
#define HA_EINK_USE_INT1 1
#endif
// ESP32 Feathers only. Keep light sleep for short waits and polling.
#ifndef HA_EINK_DEEP_SLEEP
#define HA_EINK_DEEP_SLEEP 1
#endif
#ifndef HA_EINK_SLEEP_CPU
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
#define HA_EINK_SLEEP_CPU 0  // modem sleep only, keep polling Movement
#else
#define HA_EINK_SLEEP_CPU (!HA_EINK_ALWAYS_AWAKE)
#endif
#endif
#ifndef HA_EINK_WINDOWED_WIFI
#define HA_EINK_WINDOWED_WIFI (!HA_EINK_ALWAYS_AWAKE)
#endif
#ifndef HA_EINK_CONTINUOUS_SCAN
#define HA_EINK_CONTINUOUS_SCAN HA_EINK_ALWAYS_AWAKE
#endif

namespace power {
constexpr bool sleepCpu = HA_EINK_SLEEP_CPU;
constexpr bool windowed = HA_EINK_WINDOWED_WIFI;
constexpr bool continuousScan = HA_EINK_CONTINUOUS_SCAN;
constexpr uint32_t updateSeconds = HA_EINK_UPDATE_SECONDS;
constexpr uint32_t expirySeconds = 3 * updateSeconds;
constexpr uint32_t publishSeconds = 900;  // existing HA automation
// Poll for a resume on the quarter-hour. Boards already using that cadence
// at home check every half-hour while holding the panel.
constexpr uint32_t pausedSeconds = updateSeconds < publishSeconds ? publishSeconds : 2 * publishSeconds;
constexpr uint32_t offsetSeconds = 8;     // forecast lookup and MQTT delivery
constexpr uint32_t clockRetryMs = 60000;
constexpr uint32_t joinMs = 12000, receiveMs = 4000, disconnectMs = 200;
constexpr uint32_t maxRetryMs = 300000;
constexpr uint32_t thermoMs = 60000;
static_assert(updateSeconds >= 60 && publishSeconds % updateSeconds == 0,
              "Choose a check-in interval of at least a minute dividing 900 s");
static_assert(offsetSeconds < updateSeconds && expirySeconds > updateSeconds,
              "Check the MQTT timing settings");
}  // namespace power
