#pragma once

#include <math.h>
#include <stdint.h>

// Single-cell VBAT plausibility check with headroom for ADC error. On USB
// alone the charger can still produce a plausible reading at the empty JST.
inline bool plausibleBatteryVoltage(float volts) {
  return volts >= 2.5f && volts <= 4.5f;
}

#if defined(ARDUINO_ARCH_ESP32)
inline float readBatteryVoltage() {
  static_assert(A13 == 35, "Original HUZZAH32 VBAT divider requires GPIO35");
  // ADC1 works alongside Wi-Fi. The Arduino core's default 11 dB range
  // covers the on-board 1:2 divider. Allow settling between conversions.
  constexpr unsigned samples = 16;
  constexpr float voltsPerMv = 2.0f / 1000.0f;
  uint32_t total = 0, low = UINT32_MAX, high = 0;
  for (unsigned i = 0; i < samples; ++i) {
    if (i) delay(1);
    const uint32_t mv = analogReadMilliVolts(A13);
    if (!plausibleBatteryVoltage(mv * voltsPerMv)) return NAN;
    if (mv < low) low = mv;
    if (mv > high) high = mv;
    total += mv;
  }
  // Reject a rail swinging by more than 300 mV during this short burst.
  if (high - low > 150) return NAN;
  return total * voltsPerMv / samples;
}
#endif
