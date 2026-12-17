#pragma once

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "Snapshot.h"

namespace dashboard {

// The v1 MQTT snapshot carries whole degrees Fahrenheit.
inline int16_t snapshotCelsius(int16_t fahrenheit) {
  if (fahrenheit == kUnknown) return kUnknown;
  return int16_t(roundf((fahrenheit - 32) * 5.0f / 9.0f));
}

// Use the snapshot's local time, including in zones offset from UTC by
// part of an hour. A missing minute is different from an empty pie at :00.
inline int snapshotMinute(const Snapshot& sample, Screen mode) {
  if (mode != Screen::Fresh) return -1;
  const char* time = sample.time;
  const char* colon = strchr(time, ':');
  if (!colon || (colon != time + 1 && colon != time + 2)) return -1;
  if (time[0] < '0' || time[0] > '9' || colon[-1] < '0' || colon[-1] > '9') return -1;
  if (colon[1] < '0' || colon[1] > '5' || colon[2] < '0' || colon[2] > '9') return -1;
  if (colon[3] && colon[3] != ' ' && colon[3] != ':') return -1;
  return 10 * (colon[1] - '0') + (colon[2] - '0');
}

inline bool batteryLabel(float volts, char (&text)[8]) {
  if (!isfinite(volts) || volts < 0 || volts >= 10) return false;
  const unsigned cv = unsigned(volts * 100 + 0.5f);
  snprintf(text, sizeof(text), "%u.%02u V", cv / 100, cv % 100);
  return true;
}

}  // namespace dashboard
