// C++17 host test with calibrated millivolt samples in place of the ESP32 ADC.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#define ARDUINO_ARCH_ESP32 1
constexpr uint8_t A13 = 35;
uint32_t readings[16];
unsigned calls = 0;

uint32_t analogReadMilliVolts(uint8_t pin) {
  assert(pin == 35 && calls < 16);
  return readings[calls++];
}

void delay(unsigned ms) { assert(ms == 1); }

#include "../firmware/HAeInk/HuzzahBattery.h"

void fillSamples(uint32_t mv) {
  calls = 0;
  for (auto& sample : readings) sample = mv;
}

int main() {
  fillSamples(2100);
  assert(fabsf(readBatteryVoltage() - 4.2f) < 0.0001f && calls == 16);
  fillSamples(1800);
  for (unsigned i = 0; i < 8; ++i) readings[i] = 1900;
  assert(fabsf(readBatteryVoltage() - 3.7f) < 0.0001f && calls == 16);

  fillSamples(1800);
  readings[15] = 2000;  // Unstable even though all individual samples look plausible.
  assert(isnan(readBatteryVoltage()));
  for (auto bad : {0u, 1249u, 2251u, 3100u}) {
    fillSamples(1900);
    readings[8] = bad;
    assert(isnan(readBatteryVoltage()));
  }
  fillSamples(1850);
  assert(fabsf(readBatteryVoltage() - 3.7f) < 0.0001f);
  std::puts("HUZZAH32 battery voltage tests passed.");
}
