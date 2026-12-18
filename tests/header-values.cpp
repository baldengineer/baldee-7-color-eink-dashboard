// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "../firmware/HAeInk/HeaderValues.h"

int main() {
  auto temperature = [](int16_t quarters, const char* whole, int fraction) {
    dashboard::TemperatureLabel value(quarters);
    assert(!strcmp(value.whole, whole) && value.fraction == fraction);
  };
  temperature(kUnknown, "?", 0);
  temperature(0, "0", 0);
  temperature(1, "", 1);
  temperature(-2, "-", 2);
  temperature(88, "22", 0);
  temperature(89, "22", 1);
  temperature(90, "22", 2);
  temperature(-91, "-22", 3);
  temperature(-427, "-106", 3);

  assert(dashboard::humidityQuarters(kUnknown) == -1);
  assert(dashboard::humidityQuarters(101) == -1);
  for (int rh = 0; rh <= 100; ++rh) {
    int nearest = 0;
    for (int level : {25, 75, 100}) {
      if (std::abs(rh - level) <= std::abs(rh - nearest)) nearest = level;
    }
    assert(dashboard::humidityQuarters(rh) * 25 == nearest);
  }

  Snapshot sample{};
  assert(dashboard::snapshotMinute(sample, Screen::Fresh) == -1);
  // Deliberately keep the UTC timestamp fixed. The display uses the
  // snapshot's local minute, including on a later manual redraw.
  sample.ts = kEarliestEpoch;
  for (int minute = 0; minute < 60; ++minute) {
    snprintf(sample.time, sizeof(sample.time), "8:%02d AM", minute);
    assert(dashboard::snapshotMinute(sample, Screen::Fresh) == minute);
    assert(dashboard::snapshotMinute(sample, Screen::Stale) == -1);
    assert(dashboard::snapshotMinute(sample, Screen::Waiting) == -1);
    snprintf(sample.time, sizeof(sample.time), "12:%02d PM", minute);
    assert(dashboard::snapshotMinute(sample, Screen::Fresh) == minute);
  }
  const char* invalid[] = {"missing", "7:", "7:1", "7:60 PM", "7:002", "x:30"};
  for (const char* value : invalid) {
    strcpy(sample.time, value);
    assert(dashboard::snapshotMinute(sample, Screen::Fresh) == -1);
  }

  char label[8];
  assert(!dashboard::batteryLabel(NAN, label));
  assert(!dashboard::batteryLabel(INFINITY, label));
  assert(dashboard::batteryLabel(3.702f, label) && !strcmp(label, "3.70 V"));
  assert(dashboard::batteryLabel(3.998f, label) && !strcmp(label, "4.00 V"));
  assert(dashboard::batteryLabel(4.086f, label) && !strcmp(label, "4.09 V"));
  std::puts("Celsius, humidity, snapshot minute and battery label tests passed.");
}
