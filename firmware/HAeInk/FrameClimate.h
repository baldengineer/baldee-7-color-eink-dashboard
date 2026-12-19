#pragma once

#include <math.h>
#include "Snapshot.h"

// Keep local readings independent of the age and availability of HA data.
struct FrameClimate {
  float celsius = NAN, humidity = NAN;

  void record(float temperatureC, float rh) {
    celsius = temperatureC;
    humidity = rh;
  }

  int16_t quarterDegreesC() const {
    return isfinite(celsius) ? int16_t(roundf(celsius * 4)) : kUnknown;
  }
};
