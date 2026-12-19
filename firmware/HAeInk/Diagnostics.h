#pragma once

#include <ArduinoJson.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "DashboardState.h"
#include "PowerConfig.h"
#if HA_EINK_ESP32
#include "HuzzahBattery.h"
#include "TapDiagnostics.h"
#endif

// One MQTT device per board. Only the input snapshot is shared by displays.
struct Diagnostics {
  char id[18];  // eink- followed by the twelve hex digits of the Wi-Fi MAC
  char configTopic[56], stateTopic[56], availabilityTopic[56];
  static constexpr uint32_t intervalMs = power::updateSeconds * 1000UL;
#if HA_EINK_ESP32
  static constexpr size_t configSize = 5120, stateSize = 512;
  // The session is copied into RTC memory across sleep. Own the text.
  char resetReason[20] = "Unknown";
  TapDiagnostics movement{};
#else
  static constexpr size_t configSize = 3200, stateSize = 256;
#endif

  void identify(const uint8_t mac[6]) {
    snprintf(id, sizeof(id), "eink-%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    snprintf(configTopic, sizeof(configTopic), "homeassistant/device/%s/config", id);
    snprintf(stateTopic, sizeof(stateTopic), "eink/home/v1/%s/diagnostics", id);
    snprintf(availabilityTopic, sizeof(availabilityTopic), "eink/home/v1/%s/availability", id);
  }

  size_t discovery(char (&out)[configSize], bool paused = false) const {
#if defined(ARDUINO_FEATHERS3NEO)
    static constexpr char deviceName[] = "eInk Dashboard FeatherS3 Neo";
    static constexpr char model[] = "Unexpected Maker FeatherS3 Neo";
    static constexpr char memoryName[] = "Free heap";
#elif defined(ARDUINO_FEATHER_ESP32)
    static constexpr char deviceName[] = "eInk Dashboard HUZZAH32";
    static constexpr char model[] = "Adafruit HUZZAH32 ESP32 Feather";
    static constexpr char memoryName[] = "Free heap";
#elif defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
    static constexpr char deviceName[] = "eInk Dashboard HUZZAH ESP8266";
    static constexpr char model[] = "Adafruit HUZZAH ESP8266";
    static constexpr char memoryName[] = "Free heap";
#else
    static constexpr char deviceName[] = "eInk Dashboard";
    static constexpr char model[] = "Arduino UNO R4 WiFi";
    static constexpr char memoryName[] = "Free memory";
#endif
    JsonDocument doc;
    doc["device"]["identifiers"][0] = id;
    doc["device"]["name"] = deviceName;
    doc["device"]["manufacturer"] = "BaldEE";
    doc["device"]["model"] = model;
    doc["origin"]["name"] = "HAeInk";
    doc["state_topic"] = stateTopic;
    doc["availability_topic"] = availabilityTopic;
    doc["qos"] = 1;

    enum class Kind { Sensor, Counter, Binary };
    static const struct {
      const char *key, *name, *deviceClass, *unit;
      bool diagnostic = true;
      Kind kind = Kind::Sensor;
    } entities[] = {
      {"ambient_c", "Frame temperature", "temperature", "°C", false},
      {"humidity", "Frame humidity", "humidity", "%", false},
#if HA_EINK_ESP32
      {"battery_v", "Battery voltage", "voltage", "V"},
      {"reset_reason", "Reset reason", nullptr, nullptr},
      {"int1_wakes", "INT1 wakes", nullptr, nullptr, true, Kind::Counter},
      {"tap_read_errors", "Tap read errors", nullptr, nullptr, true, Kind::Counter},
      {"tap_read_recoveries", "Tap read recoveries", nullptr, nullptr, true, Kind::Counter},
      {"tap_read_failures", "Tap retries exhausted", nullptr, nullptr, true, Kind::Counter},
      {"taps", "Detected taps", nullptr, nullptr, true, Kind::Counter},
      {"movement_mode", "Movement mode", nullptr, nullptr},
      {"int1_high", "INT1 high", nullptr, nullptr, true, Kind::Binary},
#elif !defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
      {"mcu_c", "MCU temperature", "temperature", "°C"},
#endif
      {"rssi", "Wi-Fi signal", "signal_strength", "dBm"},
      {"uptime_s", "Uptime", "duration", "s"},
      {"free_bytes", memoryName, "data_size", "B"},
      {"last_refresh", "Last display refresh", "timestamp", nullptr},
      {"refresh_ms", "Refresh duration", "duration", "ms"},
      {"stale", "Data stale", "problem", nullptr, true, Kind::Binary},
      {"fault", "Display fault", "problem", nullptr, true, Kind::Binary},
      {"updates_paused", "Updates paused", nullptr, nullptr, true, Kind::Binary},
    };
    for (const auto& entity : entities) {
      JsonObject component = doc["components"][entity.key].to<JsonObject>();
      component["platform"] = entity.kind == Kind::Binary ? "binary_sensor" : "sensor";
      component["name"] = entity.name;
      if (entity.deviceClass) component["device_class"] = entity.deviceClass;
      if (entity.diagnostic) component["entity_category"] = "diagnostic";
      component["expire_after"] = paused ? 3 * power::pausedSeconds : power::expirySeconds;
      if (entity.kind == Kind::Counter) {
        component["state_class"] = "total_increasing";
      } else if (entity.unit) {
        component["unit_of_measurement"] = entity.unit;
        component["state_class"] = "measurement";
      }
      char field[48];
      snprintf(field, sizeof(field), "%s_%s", id, entity.key);
      component["unique_id"] = field;
      snprintf(field, sizeof(field), "{{ value_json.%s }}", entity.key);
      component["value_template"] = field;
    }
    return encode(doc, out);
  }

  bool fault = false;
  bool pending = true;
  uint32_t publishedMs = 0;

  // Accumulate deltas even while disconnected so uptime survives millis() wrap.
  void tick(uint32_t now, Screen mode, bool paused = false) {
    uptimeMs += uint32_t(now - previousMs);
    previousMs = now;
    if (mode != previousMode || paused != previousPaused) {
      previousMode = mode;
      previousPaused = paused;
      pending = true;
    }
  }

  bool due(uint32_t now) const {
    return pending || now - publishedMs >= (previousPaused ? power::pausedSeconds * 1000UL : intervalMs);
  }

  void refreshed(uint32_t epoch, uint32_t durationMs) {
    refreshEpoch = epoch;
    refreshDurationMs = durationMs;
    pending = true;
  }

  size_t state(char (&out)[stateSize], float celsius, int32_t rssi, int32_t freeBytes,
               float ambientC = NAN, float humidity = NAN, float batteryVoltage = NAN) const {
    JsonDocument doc;
    doc["ambient_c"] = nullptr;
    if (isfinite(ambientC)) doc["ambient_c"] = roundf(ambientC * 10) / 10;
    doc["humidity"] = nullptr;
    if (humidity >= 0 && humidity <= 100) doc["humidity"] = roundf(humidity * 10) / 10;
#if HA_EINK_ESP32
    (void)celsius;  // Both Feathers report battery voltage instead.
    doc["reset_reason"] = resetReason;
    doc["battery_v"] = nullptr;
    if (plausibleBatteryVoltage(batteryVoltage))
      doc["battery_v"] = roundf(batteryVoltage * 100) / 100;
    doc["int1_wakes"] = movement.int1Wakes;
    doc["tap_read_errors"] = movement.readErrors;
    doc["tap_read_recoveries"] = movement.readRecoveries;
    doc["tap_read_failures"] = movement.readFailures;
    doc["taps"] = movement.taps;
    doc["movement_mode"] = movement.mode();
    doc["int1_high"] = nullptr;
    if (movement.pinEnabled) doc["int1_high"] = movement.int1High ? "ON" : "OFF";
#elif defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
    (void)celsius;
    (void)batteryVoltage;  // neither board has an onboard battery divider
#else
    (void)batteryVoltage;
    doc["mcu_c"] = nullptr;
    if (isfinite(celsius)) doc["mcu_c"] = roundf(celsius * 10) / 10;
#endif
    doc["rssi"] = nullptr;
    if (rssi < 0 && rssi >= -127) doc["rssi"] = rssi;
    doc["uptime_s"] = uint32_t(uptimeMs / 1000);
    doc["free_bytes"] = freeBytes;
    doc["last_refresh"] = nullptr;
    if (refreshEpoch) {
      const time_t completed = refreshEpoch;
      const struct tm* utc = gmtime(&completed);
      char timestamp[21];
      if (utc && strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%SZ", utc))
        doc["last_refresh"] = timestamp;
    }
    doc["refresh_ms"] = nullptr;
    if (refreshDurationMs) doc["refresh_ms"] = refreshDurationMs;
    doc["stale"] = nullptr;  // waiting at startup is neither fresh nor stale
    if (previousMode != Screen::Waiting || uptimeMs >= kStaleSeconds * 1000UL)
      doc["stale"] = previousMode == Screen::Fresh ? "OFF" : "ON";
    doc["fault"] = fault ? "ON" : "OFF";
    doc["updates_paused"] = previousPaused ? "ON" : "OFF";
    return encode(doc, out);
  }

 private:
  Screen previousMode = Screen::Waiting;
  bool previousPaused = false;
  uint64_t uptimeMs = 0;
  uint32_t previousMs = 0, refreshEpoch = 0, refreshDurationMs = 0;

  template <size_t N>
  static size_t encode(const JsonDocument& doc, char (&out)[N]) {
    if (doc.overflowed() || measureJson(doc) >= N) return 0;
    return serializeJson(doc, out, N);
  }
};
