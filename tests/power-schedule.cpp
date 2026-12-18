// Host test. All inputs are simulated UTC seconds and 32-bit elapsed ticks.
#include <cassert>
#include <cstdio>
#include "../firmware/HAeInk/PowerSchedule.h"
#include "../firmware/HAeInk/DashboardState.h"
#include "../firmware/HAeInk/FrameClimate.h"

using namespace power;
constexpr uint32_t quarter = kEarliestEpoch;
static_assert(quarter % 900 == 0);

void slots() {
  // A short or long join and a manual replay lead to the same UTC slot.
  for (uint32_t period : {60U, 900U}) {
    for (uint32_t duration : {1100U, 4280U, 21405U}) {
      const uint32_t utc = quarter + 8 + duration / 1000;
      assert(nextWindowMs(utc, duration % 1000, quarter, period) ==
             period * 1000 - duration);
    }
    assert(nextWindowMs(quarter + 7, 999, quarter, period) == period * 1000 + 1);
    // NTP corrects a fast clock. Don't skip a quarter if we woke early.
    assert(nextWindowMs(quarter - 1, 100, quarter - 900, period) == 8900);
    assert(nextWindowMs(quarter + 3, 400, quarter - 900, period) == 4600);
    assert(nextWindowMs(quarter + 8, 0, quarter, period) == period * 1000);
    assert(nextWindowMs(0, 0, 0, period) == clockRetryMs);
  }
  // Bench cadence already covers late data. Deployment retries only at
  // +45 and +120, then leaves the radio off until the next quarter.
  assert(nextWindowMs(quarter + 16, 0, 0, 60) == 52000);
  assert(nextWindowMs(quarter + 16, 0, 0, 900) == 29000);
  assert(nextWindowMs(quarter + 49, 0, quarter - 900, 900) == 71000);
  assert(nextWindowMs(quarter + 49, 0, quarter + 44, 900) == 859000);
  assert(nextWindowMs(quarter + 120, 0, 0, 900) == 788000);
  assert(nextWindowMs(quarter + 640, 123, 0, 900) == 267877);
}

void windows(uint32_t start) {
  Schedule s;
  assert(s.phase == Phase::Idle && s.waitMs(start) == 0);
  s.join(start);
  s.checkAgain(start);
  assert(s.phase == Phase::Joining && s.waitMs(start + 50) == 150);
  assert(!s.joinExpired(start + joinMs - 1));
  s.checkAgain(start + joinMs - 23);
  assert(s.waitMs(start + joinMs - 23) == 23 && s.joinExpired(start + joinMs));

  // AP down, DHCP stalled, or broker/telemetry failure. No unbounded
  // reconnect loop. Even a successful subscription alone cannot reset it.
  uint32_t now = start + joinMs;
  for (uint32_t wait : {5U, 10U, 20U, 40U, 80U, 160U, 300U, 300U}) {
    s.failure(now);
    assert(s.phase == Phase::Backoff && s.waitMs(now) == wait * 1000);
    now += wait * 1000 - 1;
    assert(s.waitMs(now) == 1 && !s.waitMs(now + 1));
    s.join(++now);
    if (wait >= 20) s.subscribed(now);
  }
  s.success();
  s.failure(now);
  assert(s.waitMs(now) == 5000);
  s.join(now += 5000);
  assert(!s.received);
  s.received = true;  // callback during SUBACK or online publish
  s.subscribed(now);
  assert(s.phase == Phase::Receiving && s.finished(now, quarter + 10, quarter));
  assert(!s.finished(now, quarter + 10, quarter - 900));
  assert(s.finished(now + 50, quarter + 10, quarter + 10));  // live catch-up
  assert(s.finished(now + receiveMs, quarter + 14, quarter - 900));
  s.join(now);
  s.subscribed(now);
  assert(!s.finished(now + receiveMs - 1, quarter + 14, quarter));
  assert(s.finished(now + receiveMs, quarter + 14, quarter));  // no retained payload
  s.disconnect(start);
  assert(s.phase == Phase::Disconnecting && s.waitMs(start + disconnectMs - 1) == 1);
  assert(!s.waitMs(start + disconnectMs));
  s.sleep(start, quarter + 12, 500, quarter);
  const uint32_t next = updateSeconds * 1000 - 4500;
  assert(s.phase == Phase::Idle && s.waitMs(start + next - 1) == 1);
  assert(!s.waitMs(start + next) && !s.waitMs(start + kDayMs));
}

void pausedWindows(uint32_t start) {
  static_assert(pausedSeconds == (updateSeconds == 900 ? 1800 : 900));
  static_assert(quarter % pausedSeconds == 0);
  const uint32_t periodMs = pausedSeconds * 1000UL;
  const uint32_t oldPause = quarter - 86400;
  Schedule s;
  s.join(start);
  s.subscribed(start);
  // Still wait for the retained message in case the owner has returned.
  assert(s.waitForSnapshot(start, quarter + 12, oldPause, false, true));
  s.received = true;
  assert(!s.waitForSnapshot(start + 40, quarter + 12, oldPause, false, true));
  s.sleep(start, quarter + 12, 500, oldPause, true);
  assert(s.waitMs(start) == periodMs - 4500);  // no +45 / +120 retries
  assert(!s.canRun(start + periodMs - 4501, false, false));
  assert(s.canRun(start + periodMs - 4500, false, false));
  s.sleep(start, quarter + 7, 999, oldPause, true);
  assert(s.waitMs(start) == periodMs + 1);
  s.sleep(start, quarter + 901, 500, oldPause, true);
  assert(s.waitMs(start) == 906500);  // next half-hour at :08 on either build
  s.sleep(start, 0, 0, oldPause, true);
  assert(s.waitMs(start) == periodMs);
  s.failure(start, true);
  assert(s.waitMs(start) == periodMs);
  s.success();
  s.sleep(start, quarter + 12, 500, quarter, false);
  assert(s.waitMs(start) == updateSeconds * 1000UL - 4500);
}

void panel(uint32_t start) {
  DashboardState d;
  Snapshot sample{};
  sample.ts = quarter;
  assert(d.nextEventMs(0) == kGuardMs);
  d.displayed(start);
  assert(d.nextEventMs(start) == kDayMs);
  assert(d.accept(sample, quarter, start) == Verdict::Fresh);
  assert(d.nextEventMs(start + 1000) == kGuardMs - 1000);
  assert(d.toggleView(start + 2000));
  assert(d.nextEventMs(start + 2000) == kManualGuardMs - 2000);
  assert(!d.toggleView(start + 3000));
  assert(d.nextEventMs(start + 3000) == kGuardMs - 3000);
  assert(!d.nextEventMs(start + kGuardMs));
  d.displayed(start + 200000);
  assert(d.accept(sample, quarter + 900, start + 900000) == Verdict::Duplicate);
  assert(d.nextEventMs(start + 900000) == 1200000);
  assert(!d.nextEventMs(start + 2100000));
  d.tick(start + 2 * kDayMs);
  assert(d.mode == Screen::Stale && d.due(start + 2 * kDayMs));
  d.displayed(start + 2 * kDayMs);
  sample.ts += 2 * kDayMs / 1000;
  assert(d.accept(sample, sample.ts, start + 2 * kDayMs) == Verdict::Fresh);
  assert(d.nextEventMs(start + 2 * kDayMs) == kGuardMs);

  FrameClimate climate;
  climate.record(start, 18, 45);
  climate.record(start + 2 * kDayMs, 21, 50);
  for (int i = 0; i < FrameClimate::slots - 1; ++i) assert(climate.history[i] == kUnknown);
  assert(climate.history[FrameClimate::slots - 1] == 210);
}

void gesturesDuringNetwork(uint32_t start) {
  Schedule s;
  assert(!s.canRun(start, true, false) && !s.canRun(start, false, true));
  s.join(start);
  assert(!s.canRun(start, true, false) && s.canRun(start, false, true));
  s.interruptJoin(start);
  assert(s.offline() && !s.canRun(start, false, true));
  assert(s.canRun(start + 19000, false, false));
  s.join(start + 19000);
  s.subscribed(start + 20000);
  const uint32_t now = start + 20100;
  assert(!s.canRun(now, true, false));
  assert(s.waitForSnapshot(now, quarter + 10, quarter - 900, false));
  assert(!s.replay && s.waitMs(now) == 40);
  assert(!s.waitForSnapshot(now + 40, quarter + 10, quarter - 900, true));
  assert(s.replay);
  s.disconnect(now + 40);
  const uint32_t closing = now + 40 + disconnectMs;
  assert(!s.canRun(closing - 1, false, true));  // still allow DISCONNECT to drain
  assert(!s.canRun(closing, true, true) && s.canRun(closing, false, true));
  s.sleep(closing, quarter + 10, 0, quarter - 900);
  assert(!s.canRun(closing, false, true));
  assert(s.canRun(closing + 19000, false, false));  // replay after the frame
  s.join(closing + 19000);
  assert(!s.replay && !s.received);
  s.replay = true;
  s.failure(closing + 20000);
  assert(!s.replay && s.waitMs(closing + 20000) == 5000);
}

int main() {
  slots();
  for (uint32_t start : {0U, UINT32_MAX - 100U, UINT32_MAX - 50000U}) {
    windows(start);
    pausedWindows(start);
    panel(start);
    gesturesDuringNetwork(start);
  }
  std::puts("Power windows, missed publications, retries and wake deadlines passed");
}
