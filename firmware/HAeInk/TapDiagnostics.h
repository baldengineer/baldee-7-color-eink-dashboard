#pragma once

#include <stdint.h>

// Part of the ESP32 session in RTC memory. Keep callbacks and pointers out.
struct TapDiagnostics {
  uint32_t int1Wakes = 0;
  uint32_t readErrors = 0, readRecoveries = 0, readFailures = 0;
  uint32_t taps = 0;

  // Snapshot taken at the regular MQTT check-in.
  bool present = false, interruptEnabled = false;
  bool pinEnabled = false, int1High = false;

  const char* mode() const {
    if (!present) return "missing";
    return interruptEnabled ? "interrupt" : "polling";
  }
};
