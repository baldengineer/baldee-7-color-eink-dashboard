// Host test. Compile as C++17 with ArduinoJson 7's src directory on the include path.
// Run for each board definition at HA_EINK_UPDATE_SECONDS=60 and 900.
#include <cassert>
#include <cstdio>
#include <string>
#include "../firmware/HAeInk/Diagnostics.h"

int main() {
  Diagnostics d;
  const uint8_t mac[] = {0x01, 0x00, 0x23, 0x45, 0xab, 0xff};
  d.identify(mac);
  assert(std::string(d.configTopic) == "homeassistant/device/eink-01002345abff/config");
  assert(std::string(d.stateTopic) == "eink/home/v1/eink-01002345abff/diagnostics");
  assert(std::string(d.availabilityTopic) == "eink/home/v1/eink-01002345abff/availability");

  char config[Diagnostics::configSize], payload[Diagnostics::stateSize];
  const size_t bytes = d.discovery(config);
  JsonDocument discovery, state;
  assert(bytes > 256 && bytes < sizeof(config) && bytes == strlen(config));
  assert(!deserializeJson(discovery, config));
  assert(discovery["device"]["identifiers"][0] == d.id);
  assert(discovery["device"]["manufacturer"] == "BaldEE");
  assert(discovery["state_topic"] == d.stateTopic);
  assert(discovery["availability_topic"] == d.availabilityTopic);
  assert(discovery["qos"] == 1);
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  constexpr size_t count = 9;
  assert(discovery["device"]["name"] == "eInk Dashboard HUZZAH ESP8266");
  assert(discovery["device"]["model"] == "Adafruit HUZZAH ESP8266");
  assert(discovery["components"]["free_bytes"]["name"] == "Free heap");
  assert(discovery["components"]["mcu_c"].isUnbound());
  assert(discovery["components"]["battery_v"].isUnbound());
#elif HA_EINK_ESP32
  constexpr size_t count = 10;
#if defined(ARDUINO_FEATHERS3NEO)
  assert(discovery["device"]["name"] == "eInk Dashboard FeatherS3 Neo");
  assert(discovery["device"]["model"] == "Unexpected Maker FeatherS3 Neo");
#else
  assert(discovery["device"]["name"] == "eInk Dashboard HUZZAH32");
  assert(discovery["device"]["model"] == "Adafruit HUZZAH32 ESP32 Feather");
#endif
  assert(discovery["components"]["free_bytes"]["name"] == "Free heap");
  assert(discovery["components"]["mcu_c"].isUnbound());
  JsonObjectConst battery = discovery["components"]["battery_v"].as<JsonObjectConst>();
  assert(battery["name"] == "Battery voltage");
  assert(battery["device_class"] == "voltage" && battery["unit_of_measurement"] == "V");
  assert(battery["state_class"] == "measurement");
#else
  constexpr size_t count = 10;
  assert(discovery["device"]["name"] == "eInk Dashboard");
  assert(discovery["device"]["model"] == "Arduino UNO R4 WiFi");
  assert(discovery["components"]["free_bytes"]["name"] == "Free memory");
  assert(discovery["components"]["mcu_c"]["name"] == "MCU temperature");
  assert(discovery["components"]["battery_v"].isUnbound());
#endif
  assert(discovery["components"].size() == count);
  Diagnostics other;
  const uint8_t secondMac[] = {0x01, 0x00, 0x23, 0x45, 0xab, 0xfe};
  other.identify(secondMac);
  assert(strcmp(other.configTopic, d.configTopic) != 0);
  assert(strcmp(other.stateTopic, d.stateTopic) != 0);
  assert(strcmp(other.availabilityTopic, d.availabilityTopic) != 0);

  size_t largestState = 0;
  auto read = [&](float temperature = 29.25f, int rssi = -58,
                  float ambientC = NAN, float humidity = NAN, float batteryV = NAN) {
    const size_t n = d.state(payload, temperature, rssi, 12000, ambientC, humidity, batteryV);
    assert(n && n < sizeof(payload) && n == strlen(payload));
    assert(!deserializeJson(state, payload));
    assert(state.size() == count);
#if HA_EINK_ESP32
    assert(state["mcu_c"].isUnbound());
    if (!isfinite(batteryV)) assert(state["battery_v"].isNull());
#elif defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
    assert(state["mcu_c"].isUnbound() && state["battery_v"].isUnbound());
#else
    assert(state["battery_v"].isUnbound());
    if (!isfinite(temperature)) assert(state["mcu_c"].isNull());
#endif
    if (n > largestState) largestState = n;
  };
  d.tick(100, Screen::Waiting);
  assert(d.due(100));
  read(NAN, 0);
  for (JsonPairConst field : discovery["components"].as<JsonObjectConst>()) {
    const std::string key = field.key().c_str();
    JsonVariantConst entity = field.value();
    assert(!state[key].isUnbound());
    assert(entity["unique_id"] == std::string(d.id) + "_" + key);
    assert(entity["value_template"] == "{{ value_json." + key + " }}");
    if (key == "ambient_c" || key == "humidity") {
      assert(entity["entity_category"].isUnbound());
      assert(entity["device_class"] == (key == "ambient_c" ? "temperature" : "humidity"));
      assert(entity["unit_of_measurement"] == (key == "ambient_c" ? "°C" : "%"));
      assert(entity["state_class"] == "measurement");
    } else {
      assert(entity["entity_category"] == "diagnostic");
    }
    assert(entity["expire_after"] == 3 * HA_EINK_UPDATE_SECONDS);
    const bool binary = key == "stale" || key == "fault";
    assert(entity["platform"] == (binary ? "binary_sensor" : "sensor"));
  }
  for (const char* key : {"last_refresh", "refresh_ms", "rssi", "stale",
                          "ambient_c", "humidity"})
    assert(state[key].isNull());
  assert(state["fault"] == "OFF");
  d.publishedMs = 100;
  d.pending = false;
  assert(!d.due(99 + Diagnostics::intervalMs) && d.due(100 + Diagnostics::intervalMs));
  d.tick(kStaleSeconds * 1000, Screen::Waiting);
  read();
  assert(state["stale"] == "ON");

  d.tick(2200000, Screen::Fresh);
  assert(d.pending);
  d.refreshed(0, 17200);  // a completed frame without a synchronized clock
  read();
  assert(state["last_refresh"].isNull() && state["refresh_ms"] == 17200);
  d.refreshed(1704067200, 17358);
  read(29.25f, -58, -2.25f, 48.16f, 3.786f);
  assert(fabs(state["ambient_c"].as<double>() + 2.3) < 0.001);
  assert(fabs(state["humidity"].as<double>() - 48.2) < 0.001);
  assert(state["last_refresh"] == "2024-01-01T00:00:00Z");
  assert(state["refresh_ms"] == 17358 && state["stale"] == "OFF");
  assert(state["rssi"] == -58 && state["free_bytes"] == 12000);
  assert(state["uptime_s"] == 2200);
#if HA_EINK_ESP32
  assert(fabs(state["battery_v"].as<double>() - 3.79) < 0.001);
  for (float bad : {0.0f, 2.49f, 4.51f, INFINITY, NAN}) {
    read(NAN, -58, 21, 42, bad);
    assert(!state["battery_v"].isUnbound() && state["battery_v"].isNull());
  }
#elif !defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  assert(fabs(state["mcu_c"].as<double>() - 29.3) < 0.001);
#endif
  read(29, -58, NAN, 0);
  assert(state["ambient_c"].isNull() && state["humidity"] == 0);
  read(29, -58, 0, 101);
  assert(state["ambient_c"] == 0 && state["humidity"].isNull());

  d.fault = true;
  d.tick(4400000, Screen::Stale);
  read(NAN, -58, 24, 100);
  assert(state["ambient_c"] == 24 && state["humidity"] == 100);
  assert(state["stale"] == "ON" && state["fault"] == "ON");
  assert(state["last_refresh"] == "2024-01-01T00:00:00Z" && state["refresh_ms"] == 17358);
  d.tick(UINT32_MAX - 100, Screen::Stale);
  d.publishedMs = UINT32_MAX - 100;
  d.pending = false;
  d.tick(59900, Screen::Stale);
  assert(d.due(59900) == (Diagnostics::intervalMs <= 60001));
  assert(d.due(d.publishedMs + Diagnostics::intervalMs));
  read(100.7f, -127, -39.8f, 99.9f, 4.19f);
  assert(state["uptime_s"] == 4295027);

  DashboardState dashboard;
  Snapshot snapshot{};
  snapshot.ts = 1704067200;
  assert(dashboard.accept(snapshot, snapshot.ts + kStaleSeconds - 1, 0) == Verdict::Fresh);
  d.tick(60000, dashboard.mode);
  d.pending = false;
  dashboard.tick(1000);
  d.tick(61000, dashboard.mode);
  assert(d.pending);
  read();
  assert(state["stale"] == "ON" && state["fault"] == "ON");
  std::printf("Diagnostics passed. Discovery %zu bytes, largest tested state %zu bytes.\n",
              bytes, largestState);
}
