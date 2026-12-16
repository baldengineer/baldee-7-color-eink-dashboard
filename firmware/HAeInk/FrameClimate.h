#pragma once

#include <math.h>
#include "Snapshot.h"

// Keep local readings independent of the age and availability of HA data.
// Each slot holds the latest reading in a 15-minute interval, in tenths of °F.
struct FrameClimate {
  static constexpr int slots = 25;
  static constexpr uint32_t intervalMs = 15UL * 60 * 1000;
  int16_t history[slots];
  float celsius = NAN, humidity = NAN;
  uint32_t slotStart = 0;

  FrameClimate() {
    for (auto& value : history) value = kUnknown;
  }

  void record(uint32_t now, float temperatureC, float rh) {
    const uint32_t steps = (now - slotStart) / intervalMs;
    if (steps) {
      slotStart += steps * intervalMs;
      for (int i = 0; i < slots; ++i) {
        history[i] = i + steps < slots ? history[i + steps] : kUnknown;
      }
    }
    celsius = temperatureC;
    humidity = rh;
    history[slots - 1] = isfinite(celsius) ? int16_t(roundf(celsius * 18 + 320)) : kUnknown;
  }

  int16_t degreesF() const {
    return isfinite(celsius) ? int16_t(roundf(celsius * 1.8f + 32)) : kUnknown;
  }
};
