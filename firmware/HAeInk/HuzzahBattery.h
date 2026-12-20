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
#if defined(ARDUINO_FEATHERS3NEO)
  static_assert(VBAT_SENSE == 2, "FeatherS3 Neo VBAT divider requires GPIO2");
  constexpr auto pin = VBAT_SENSE;
  // Three settling intervals keep a full check to about 750 ms.
  constexpr unsigned samples = 4;
  constexpr unsigned settleMs = 250;
  // R2 (442 kOhm) above the sense node, R5 (160 kOhm) below.
  constexpr float voltsPerMv = (442.0f + 160.0f) / 160.0f / 1000.0f;
#else
  static_assert(A13 == 35, "Original HUZZAH32 VBAT divider requires GPIO35");
  constexpr auto pin = A13;
  constexpr unsigned samples = 16;
  constexpr unsigned settleMs = 1;
  constexpr float voltsPerMv = 2.0f / 1000.0f;
#endif
  // Both pins use ADC1, which works alongside Wi-Fi.
  uint32_t total = 0, low = UINT32_MAX, high = 0;
  for (unsigned i = 0; i < samples; ++i) {
    if (i) delay(settleMs);
    const uint32_t mv = analogReadMilliVolts(pin);
    if (!plausibleBatteryVoltage(mv * voltsPerMv)) return NAN;
    if (mv < low) low = mv;
    if (mv > high) high = mv;
    total += mv;
  }
  // Reject a rail swinging by more than 300 mV across the samples.
  if ((high - low) * voltsPerMv > 0.30f) return NAN;
  return total * voltsPerMv / samples;
}
#endif
