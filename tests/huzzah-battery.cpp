// C++17 host test with calibrated millivolt samples in place of the ESP32 ADC.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#define ARDUINO_ARCH_ESP32 1
#if defined(ARDUINO_FEATHERS3NEO)
constexpr uint8_t VBAT_SENSE = 2, batteryPin = VBAT_SENSE;
// 442k over 160k. 80 mV at this ADC is 301 mV at the battery.
constexpr uint32_t fullMv = 1116, lowMv = 957, highMv = 1010;
constexpr uint32_t minMv = 665, maxMv = 1196, maxSpreadMv = 79;
#else
constexpr uint8_t A13 = 35;
constexpr uint8_t batteryPin = A13;
constexpr uint32_t fullMv = 2100, lowMv = 1800, highMv = 1900;
constexpr uint32_t minMv = 1250, maxMv = 2250, maxSpreadMv = 150;
#endif
uint32_t readings[16];
unsigned calls = 0;

uint32_t analogReadMilliVolts(uint8_t pin) {
  assert(pin == batteryPin && calls < 16);
  return readings[calls++];
}

void delay(unsigned ms) { assert(ms == 1); }

#include "../firmware/HAeInk/HuzzahBattery.h"

void fillSamples(uint32_t mv) {
  calls = 0;
  for (auto& sample : readings) sample = mv;
}

int main() {
  // Allow half an ADC millivolt of rounding, referred to the battery.
  fillSamples(fullMv);
  assert(fabsf(readBatteryVoltage() - 4.2f) < 0.002f && calls == 16);
  fillSamples(lowMv);
  for (unsigned i = 0; i < 8; ++i) readings[i] = highMv;
  assert(fabsf(readBatteryVoltage() - 3.7f) < 0.002f && calls == 16);

  fillSamples(lowMv);
  readings[15] += maxSpreadMv;
  assert(isfinite(readBatteryVoltage()));
  fillSamples(lowMv);
  readings[15] += maxSpreadMv + 1;  // Just beyond the 300 mV battery limit.
  assert(isnan(readBatteryVoltage()));
  for (auto bad : {0u, minMv - 1, maxMv + 1, 3100u}) {
    fillSamples(bad);
    assert(isnan(readBatteryVoltage()));
  }
  for (auto limit : {minMv, maxMv}) {
    fillSamples(limit);
    assert(isfinite(readBatteryVoltage()));
    fillSamples(limit);
    readings[8] = limit == minMv ? minMv - 1 : maxMv + 1;
    assert(isnan(readBatteryVoltage()));
  }
  std::puts("ESP32 battery voltage tests passed.");
}
