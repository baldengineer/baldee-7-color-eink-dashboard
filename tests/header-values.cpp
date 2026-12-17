// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../firmware/HAeInk/HeaderValues.h"

int main() {
  assert(dashboard::snapshotCelsius(kUnknown) == kUnknown);
  assert(dashboard::snapshotCelsius(32) == 0);
  assert(dashboard::snapshotCelsius(72) == 22);
  assert(dashboard::snapshotCelsius(81) == 27);
  assert(dashboard::snapshotCelsius(31) == -1);
  assert(dashboard::snapshotCelsius(-40) == -40);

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
  std::puts("Celsius, snapshot minute and battery label tests passed.");
}
