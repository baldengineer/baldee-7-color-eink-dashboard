#pragma once

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "Snapshot.h"

namespace dashboard {

// Nearest of 0, 25, 75 and 100% for whole-percent readings. Round ties up.
inline int humidityQuarters(int16_t percent) {
  if (percent < 0 || percent > 100) return -1;
  if (percent < 13) return 0;
  if (percent < 50) return 1;
  if (percent < 88) return 3;
  return 4;
}

// The GFX fonts have no fraction glyphs. Keep the sign even for -1/4,
// and omit the leading zero when the fraction stands alone.
struct TemperatureLabel {
  char whole[7] = "?";
  uint8_t fraction = 0;

  explicit TemperatureLabel(int16_t quarters) {
    if (quarters == kUnknown) return;
    const int magnitude = quarters < 0 ? -quarters : quarters;
    fraction = magnitude % 4;
    if (magnitude && magnitude < 4) strcpy(whole, quarters < 0 ? "-" : "");
    else snprintf(whole, sizeof(whole), "%d", quarters / 4);
  }
};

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
