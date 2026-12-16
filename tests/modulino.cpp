// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cmath>
#include <cstdio>
#include "../firmware/HAeInk/DashboardState.h"
#include "../firmware/HAeInk/FrameClimate.h"
#include "../firmware/HAeInk/Knocks.h"
#include "../firmware/HAeInk/Thermo.h"

void gestures() {
  Knocks knocks;
  constexpr uint32_t gap = Knocks::gapMs, debounce = Knocks::debounceMs;
  assert(knocks.update(0, true) == Gesture::None);
  assert(knocks.update(debounce - 1, true) == Gesture::None);  // ringing
  assert(knocks.update(debounce, true) == Gesture::None);
  assert(knocks.update(debounce + gap, false) == Gesture::None);
  assert(knocks.update(debounce + gap + 1, false) == Gesture::Double);
  assert(knocks.update(1000, false) == Gesture::None);  // report only once

  // A third tap at the gap boundary must not first trigger a double.
  assert(knocks.update(1100, true) == Gesture::None);
  assert(knocks.update(1300, true) == Gesture::None);
  assert(knocks.update(1300 + gap, true) == Gesture::None);
  assert(knocks.update(1300 + 2 * gap + 1, false) == Gesture::Triple);

  // A burst long enough to wrap a byte counter must not become a double.
  for (int i = 0; i < 258; ++i)
    assert(knocks.update(3000 + i * debounce, true) == Gesture::None);
  assert(knocks.update(40000, false) == Gesture::None);

  // A late tap ends one group and starts the next, even across millis() wrap.
  assert(knocks.update(UINT32_MAX - 300, true) == Gesture::None);
  assert(knocks.update(UINT32_MAX - 100, true) == Gesture::None);
  assert(knocks.update(gap - 100, true) == Gesture::Double);
  assert(knocks.update(550, true) == Gesture::None);
  assert(knocks.update(1100, false) == Gesture::Double);
  assert(knocks.update(1300, true) == Gesture::None);
  knocks.reset();
  assert(knocks.update(1450, true) == Gesture::None);
  assert(knocks.update(2000, false) == Gesture::None);
}

void refreshAndView() {
  DashboardState d;
  assert(d.mode == Screen::Waiting && d.view == View::Dashboard);
  d.requestRefresh();
  assert(!d.due(kGuardMs - 1) && d.due(kGuardMs));
  d.displayed(kGuardMs);

  d.toggleView();
  assert(d.view == View::Entries && !d.due(2 * kGuardMs - 1));
  assert(d.due(2 * kGuardMs));
  d.toggleView();
  assert(d.view == View::Dashboard && !d.due(2 * kGuardMs));

  // An explicit refresh survives a canceled view change and is consumed once.
  d.requestRefresh();
  d.toggleView();
  d.toggleView();
  assert(d.mode == Screen::Waiting && d.due(2 * kGuardMs));
  d.displayed(2 * kGuardMs);
  assert(!d.due(2 * kGuardMs + 1));
  d.requestRefresh();
  d.requestRefresh();
  assert(!d.due(3 * kGuardMs - 1) && d.due(3 * kGuardMs));
  d.displayed(3 * kGuardMs);
  assert(!d.due(4 * kGuardMs));
}

void sampleChanges() {
  DashboardState d;
  Snapshot sample{};
  sample.ts = kEarliestEpoch;
  assert(d.accept(sample, sample.ts, 0) == Verdict::Fresh);
  d.toggleView();
  assert(d.mode == Screen::Fresh && d.due(kGuardMs));
  d.displayed(kGuardMs);

  // A newer sample stays queued even if the user returns to the shown view.
  d.toggleView();
  sample.ts += 200;
  assert(d.accept(sample, sample.ts, 200000) == Verdict::Fresh);
  d.toggleView();
  assert(d.view == View::Entries && d.sample.ts == sample.ts);
  assert(!d.due(2 * kGuardMs - 1) && d.due(2 * kGuardMs));
  d.displayed(2 * kGuardMs);

  // A user refresh cannot extend the sample's lifetime or bypass the guard.
  const uint32_t expiry = 200000 + kStaleSeconds * 1000;
  d.requestRefresh();
  d.tick(expiry - 1);
  assert(d.mode == Screen::Fresh && d.due(expiry - 1));
  d.displayed(expiry - 1);
  d.tick(expiry);
  assert(d.mode == Screen::Stale && d.view == View::Entries);
  const uint32_t staleFrame = expiry - 1 + kGuardMs;
  assert(!d.due(staleFrame - 1) && d.due(staleFrame));
  d.displayed(staleFrame);
  d.requestRefresh();
  d.toggleView();
  assert(d.mode == Screen::Stale && d.view == View::Dashboard);
  sample.ts += kStaleSeconds + kGuardMs / 1000;
  assert(d.accept(sample, sample.ts, staleFrame + 1) == Verdict::Fresh);
  assert(d.mode == Screen::Fresh && d.view == View::Dashboard);
  assert(!d.due(staleFrame + kGuardMs - 1) && d.due(staleFrame + kGuardMs));
}

void climateHistory() {
  FrameClimate c;
  constexpr uint32_t quarter = 15 * 60 * 1000, sixHours = 24 * quarter;
  assert(c.degreesF() == kUnknown && std::isnan(c.humidity));
  for (auto value : c.history) assert(value == kUnknown);
  c.record(0, 0, 0);
  assert(c.degreesF() == 32 && c.humidity == 0);
  c.record(quarter - 1, 21.25f, 55);
  assert(c.degreesF() == 70 && c.history[24] == 703);
  c.record(quarter, NAN, NAN);
  assert(c.degreesF() == kUnknown && std::isnan(c.humidity));
  assert(c.history[23] == 703 && c.history[24] == kUnknown);
  c.record(sixHours, -10, 50);
  assert(c.history[0] == 703 && c.history[24] == 140);
  for (int i = 1; i < 24; ++i) assert(c.history[i] == kUnknown);
  c.record(2 * sixHours + quarter, 25, NAN);
  for (int i = 0; i < 24; ++i) assert(c.history[i] == kUnknown);
  assert(c.history[24] == 770 && c.degreesF() == 77);

  c.record(UINT32_MAX, 5, 40);
  const uint32_t next = c.slotStart + quarter;
  c.record(next, 10, 45);
  assert(c.history[23] == 410 && c.history[24] == 500);
}

void sensorSamples() {
  float celsius = NAN, rh = NAN;
  uint8_t gxht[] = {0x66, 0x66, 0x93, 0x80, 0x00, 0xa2};
  assert(Thermo::decodeGXHT30C(gxht, celsius, rh));
  assert(std::fabs(celsius - 25) < 0.001 && std::fabs(rh - 50.001) < 0.001);
  for (auto& byte : gxht) {
    byte ^= 1;
    assert(!Thermo::decodeGXHT30C(gxht, celsius, rh));
    byte ^= 1;
  }

  uint8_t hs[] = {0x20, 0x00, 0x80, 0x03};  // two unused low bits must be ignored
  assert(Thermo::decodeHS3003(hs, celsius, rh));
  assert(std::fabs(celsius - 42.505) < 0.001 && std::fabs(rh - 50.003) < 0.001);
  for (int status = 1; status <= 3; ++status) {
    hs[0] = uint8_t(0x20 | (status << 6));
    assert(!Thermo::decodeHS3003(hs, celsius, rh));
  }
}

int main() {
  gestures();
  refreshAndView();
  sampleChanges();
  climateHistory();
  sensorSamples();
  std::puts("Modulino gesture, refresh, history and sensor tests passed.");
}
