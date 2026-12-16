// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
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
  static_assert(kManualGuardMs == 30000 && kGuardMs == 180000);
  // Run both gesture boundaries offline, at startup and across millis() wrap.
  for (uint32_t sleep : {uint32_t(0), uint32_t(UINT32_MAX - 20000)}) {
    for (bool doubleTap : {true, false}) {
      for (uint32_t age : {29999U, 30000U, 30001U}) {
        DashboardState d;
        if (sleep) d.displayed(sleep);
        const uint32_t now = sleep + age;
        const bool pulse = doubleTap ? d.toggleView(now) : d.requestRefresh(now);
        assert(pulse == (age < kManualGuardMs));
        assert(d.view == (doubleTap ? View::Entries : View::Dashboard));
        assert(d.mode == Screen::Waiting && d.manualPending());
        assert(d.remainingMs(now) == (pulse ? 1U : 0U));
        assert(d.due(now) == !pulse && d.due(now + 1));
        d.displayed(now + 19001);
        assert(!d.manualPending() && !d.due(now + 19001 + kGuardMs));
      }
    }
  }

  DashboardState d;
  assert(d.mode == Screen::Waiting && d.view == View::Dashboard);
  assert(!d.due(kManualGuardMs) && d.remainingMs(kManualGuardMs) == 150000);
  assert(!d.due(kGuardMs - 1) && d.due(kGuardMs));
  d.displayed(kGuardMs);

  assert(d.toggleView(kGuardMs + 1000));
  assert(!d.toggleView(kGuardMs + 2000));  // canceled, no pulse
  assert(d.view == View::Dashboard && !d.due(2 * kGuardMs));

  // Each early request gets one pulse. A canceled view change does not
  // consume an explicit refresh or restart the wait.
  d.displayed(2 * kGuardMs);
  const uint32_t sleep = 2 * kGuardMs;
  assert(d.requestRefresh(sleep + 1000));
  assert(d.toggleView(sleep + 2000));
  assert(!d.toggleView(sleep + 3000));
  assert(d.requestRefresh(sleep + 29000));
  assert(d.manualPending() && d.remainingMs(sleep + 29000) == 1000);
  assert(!d.due(sleep + 29999) && d.due(sleep + 30000));
  d.displayed(sleep + 49000);
  assert(!d.due(sleep + 49000 + kDayMs - 1) && d.due(sleep + 49000 + kDayMs));
}

void bootRecovery() {
  Snapshot sample{};
  sample.ts = kEarliestEpoch;
  DashboardState d;
  d.recover(20000, 80);  // 60 seconds before boot plus 20 seconds since boot
  assert(d.remainingMs(20000) == 160000);  // still waiting for MQTT
  assert(!d.toggleView(20000) && d.due(20000));  // taps can already draw
  assert(!d.toggleView(21000) && !d.due(21000));
  assert(d.accept(sample, sample.ts, 22000) == Verdict::Fresh);
  assert(d.remainingMs(22000) == 98000);
  d.recover(23000, 600);  // subsequent clock correction cannot move deadline
  assert(!d.due(119999) && d.due(120000));
  d.displayed(139000);
  d.recover(140000, 600);
  assert(d.requestRefresh(140000) && d.remainingMs(140000) == 29000);

  DashboardState old;
  old.recover(5000, 600);
  assert(old.accept(sample, 0, 6000) == Verdict::Unverified);
  assert(!old.due(6000));  // no premature WAITING before retained snapshot
  assert(old.accept(sample, sample.ts, 7000) == Verdict::Fresh && old.due(7000));

  DashboardState stale;
  assert(stale.accept(sample, sample.ts + kStaleSeconds, 5000) == Verdict::Stale);
  stale.recover(5000, UINT32_MAX);  // avoid multiplying an unbounded age
  assert(stale.due(5000));

  DashboardState early;
  assert(early.requestRefresh(5000));
  early.recover(12345, 29);  // safe age rounded down to whole seconds
  assert(early.remainingMs(12345) == 1000);
  assert(!early.due(13344) && early.due(13345));

  DashboardState late;
  late.recover(179999, 150);  // a conservative timestamp never adds a wait
  assert(late.accept(sample, sample.ts, 179999) == Verdict::Fresh);
  assert(late.remainingMs(179999) == 1 && late.due(180000));

  DashboardState offline;
  offline.displayed(50000);  // manual frame before network time arrived
  offline.recover(51000, 600);
  assert(offline.accept(sample, sample.ts, 51000) == Verdict::Fresh);
  assert(offline.remainingMs(51000) == 179000);
}

void sampleChanges() {
  DashboardState d;
  Snapshot sample{};
  sample.ts = kEarliestEpoch;
  assert(d.accept(sample, sample.ts, 0) == Verdict::Fresh);
  assert(d.toggleView(1000));
  assert(d.mode == Screen::Fresh && d.due(kManualGuardMs));
  d.displayed(50000);

  // A newer sample stays queued even if the user returns to the shown view.
  assert(d.toggleView(55000));
  sample.ts += 200;
  assert(d.accept(sample, sample.ts, 60000) == Verdict::Fresh);
  assert(!d.toggleView(65000));
  assert(d.view == View::Entries && d.sample.ts == sample.ts);
  assert(!d.due(80000) && !d.due(229999) && d.due(230000));
  d.displayed(250000);

  // A user refresh cannot extend the sample's lifetime.
  const uint32_t expiry = 60000 + kStaleSeconds * 1000;
  assert(!d.requestRefresh(expiry - 1));
  d.tick(expiry - 1);
  assert(d.mode == Screen::Fresh && d.due(expiry - 1));
  d.displayed(expiry - 1);
  d.tick(expiry);
  assert(d.mode == Screen::Stale && d.view == View::Entries);
  const uint32_t staleFrame = expiry - 1 + kGuardMs;
  assert(!d.due(staleFrame - 1) && d.due(staleFrame));
  d.displayed(staleFrame);
  assert(d.requestRefresh(staleFrame + 1000));
  assert(d.toggleView(staleFrame + 2000));
  assert(d.mode == Screen::Stale && d.view == View::Dashboard);
  sample.ts += kStaleSeconds + kGuardMs / 1000;
  assert(d.accept(sample, sample.ts, staleFrame + 3000) == Verdict::Fresh);
  assert(d.mode == Screen::Fresh && d.view == View::Dashboard);
  assert(!d.due(staleFrame + 29999) && d.due(staleFrame + 30000));
  const uint32_t sleep = staleFrame + 50000;
  d.displayed(sleep);
  assert(!d.due(sleep + kGuardMs));  // no redundant automatic frame

  // All subsequent requests use the latest sleep, including across wrap.
  d.displayed(UINT32_MAX - 10000);
  sample.ts++;
  assert(d.accept(sample, sample.ts, UINT32_MAX) == Verdict::Fresh);
  assert(!d.due(19999) && !d.due(169998) && d.due(169999));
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
  bootRecovery();
  sampleChanges();
  climateHistory();
  sensorSamples();
  std::puts("Modulino gesture, refresh, history and sensor tests passed.");
}
