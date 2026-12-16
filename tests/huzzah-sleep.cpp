// C++17 host checks with ArduinoJson 7 and -DARDUINO_FEATHER_ESP32.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

// A powered IMU remains at 0x6b. Reconfiguring it on wake would consume
// the first latched tap. Fail on any access except reading TAP_SRC.
struct {
  bool latched = false;
  void beginTransmission(uint8_t address) { assert(address == 0x6b); }
  void write(uint8_t value) { assert(value == 0x1c); }
  int endTransmission(bool stop = true) { assert(!stop); return 0; }
  int requestFrom(uint8_t address, int count) {
    assert(address == 0x6b && count == 1);
    return count;
  }
  int read() {
    const int source = latched ? 0x20 : 0;
    latched = false;
    return source;
  }
} Wire;
struct { void println(const char*) {} } Serial;
#include "../firmware/HAeInk/HuzzahSleep.h"

constexpr uint64_t rtc = 1800000000123ULL;
constexpr Movement::Idle imu{500, 0x6b, true};

void eligibility() {
  power::Schedule s;
  using deepSleep::eligible;
  assert(!eligible(s, 4999, false, false, true));
  assert(!eligible(s, 60000, true, false, true));
  assert(!eligible(s, 60000, false, true, true));
  assert(!eligible(s, 60000, false, false, false));
  assert(!eligible(s, UINT32_MAX, false, false, true));
  assert(eligible(s, 60000, false, false, true) == deepSleep::enabled);
  s.join(0);
  assert(!eligible(s, 10000, false, false, true));
  s.subscribed(1000);
  assert(!eligible(s, 10000, false, false, true));
  s.disconnect(1200);
  assert(!eligible(s, 10000, false, false, true));
  s.failure(1400);
  assert(eligible(s, 5000, false, false, true) == deepSleep::enabled);
}

void wakeGesture(int taps, bool timer) {
  DashboardSession before;
  Snapshot sample{};
  sample.ts = 1800000000;
  assert(before.dashboard.accept(sample, sample.ts, 500) == Verdict::Fresh);
  before.dashboard.displayed(1000);
  before.schedule.sleep(1000, sample.ts, 0, sample.ts);
  const uint32_t window = before.schedule.waitMs(1000);
  before.climate.record(1000, 25, 55);
  before.thermoSampled = true;
  before.lastThermo = before.syncedAt = before.discoveredAt = 1000;
  before.epoch = sample.ts;
  before.discoveryPending = false;
  before.diagnostics.tick(1000, Screen::Fresh);
  before.diagnostics.refreshed(sample.ts, 19500);

  deepSleep::Checkpoint record{};
  record.save(before, imu, 1000, rtc, 30000);
  const uint32_t elapsed = timer ? 30120 : 3210;
  DashboardSession after;
  Movement movement;
  movement.useInterrupt([] { return Wire.latched; });
  Wire.latched = true;  // also possible when the timer wins
  uint32_t offset = 0;
  assert(record.restore(after, movement, offset, 60, rtc + elapsed, timer));
  const uint32_t now = offset + 60;
  assert(now == 1000 + elapsed);
  assert(after.schedule.waitMs(now) == window - elapsed);
  assert(after.dashboard.mode == Screen::Fresh && !after.dashboard.due(now));
  assert(after.dashboard.accept(sample, sample.ts, now) == Verdict::Duplicate);
  assert(after.climate.history[24] == 770 && after.thermoSampled && after.lastThermo == 1000);
  assert(after.epoch == sample.ts && after.syncedAt == 1000 && !after.discoveryPending);
  after.diagnostics.tick(now, after.dashboard.mode);
  char payload[Diagnostics::stateSize];
  assert(after.diagnostics.state(payload, NAN, -62, 100000));
  assert(strstr(payload, timer ? "\"uptime_s\":31" : "\"uptime_s\":4"));
  assert(strstr(payload, "\"refresh_ms\":19500"));
  assert(movement.remainingMs(now) == 0);
  for (int ms = 0; ms <= (taps - 1) * 250 + 460; ms += 10) {
    if (ms && ms % 250 == 0 && ms / 250 < taps) Wire.latched = true;
    const Gesture result = movement.poll(now + ms);
    assert(!Wire.latched);
    if (ms == (taps - 1) * 250 + 460)
      assert(result == (taps == 2 ? Gesture::Double : Gesture::Triple));
    else assert(result == Gesture::None && movement.active());
  }
  assert(after.dashboard.toggleView(now) == !timer);
  assert(after.dashboard.due(now) == timer);
  assert(after.dashboard.due(31000));
}

void timerAndBackoff() {
  DashboardSession session;
  constexpr uint32_t now = UINT32_MAX - 1250;
  session.schedule.failure(now);
  session.diagnostics.fault = true;
  session.savedSleep = kEarliestEpoch;
  session.triedAt = now;
  session.dashboard.displayed(now);
  assert(session.dashboard.toggleView(now));
  deepSleep::Checkpoint record{};
  record.save(session, {now, 0, true}, now, 8000, 5000);  // clock before NTP
  DashboardSession after;
  Movement missing;
  uint32_t offset = 0;
  assert(record.restore(after, missing, offset, 70, 13100, true));
  const uint32_t wake = offset + 70;
  assert(wake == now + 5100);
  assert(after.schedule.phase == power::Phase::Backoff && !after.schedule.waitMs(wake));
  after.schedule.failure(wake);
  assert(after.schedule.waitMs(wake) == 10000);
  assert(missing.remainingMs(wake) == 24900 && !missing.waitingForInterrupt());
  assert(after.dashboard.view == View::Entries && after.dashboard.remainingMs(wake) == 24900);
  assert(after.diagnostics.fault && after.savedSleep == kEarliestEpoch && after.triedAt == now);
  assert(!record.restore(after, missing, offset, 70, 13100, true));  // single use
}

// Run a whole freshness interval. Quarter-hour check-ins also retry a late
// publisher at :45 and +120 s. Duplicates must not reset expiry.
void repeatedWakes() {
  DashboardSession session;
  Snapshot sample{};
  sample.ts = 1800000000;
  assert(session.dashboard.accept(sample, sample.ts, 0) == Verdict::Fresh);
  session.dashboard.displayed(0);
  session.schedule.sleep(0, sample.ts + power::offsetSeconds, 0, sample.ts);
  session.climate.record(0, 20, 45);
  Movement::Idle saved{0, 0x6b, true};
  uint32_t now = 0, nextThermo = 60000, windows = 0;
  while (now < kStaleSeconds * 1000) {
    const uint32_t wait = power::earlier(nextThermo - now, session.schedule.waitMs(now));
    assert(wait >= 5000);
    deepSleep::Checkpoint record{};
    record.save(session, saved, now, rtc + now, wait);
    session = DashboardSession{};
    Movement sensor;
    sensor.useInterrupt([] { return Wire.latched; });
    uint32_t offset = 0;
    assert(record.restore(session, sensor, offset, 120, rtc + now + wait, true));
    now = offset + 120;
    assert(sensor.remainingMs(now) == nextThermo - now);
    assert(sensor.poll(now) == Gesture::None);
    saved = sensor.idle();
    if (session.schedule.canRun(now, false, false)) {
      ++windows;
      assert(session.dashboard.accept(sample, sample.ts + now / 1000, now) == Verdict::Duplicate);
      session.schedule.sleep(now, sample.ts + power::offsetSeconds + now / 1000, 0, sample.ts);
    }
    if (now == nextThermo) {
      session.climate.record(now, 20, 45);
      nextThermo += 60000;
    }
    session.dashboard.tick(now);
    assert(session.dashboard.due(now) == (now == kStaleSeconds * 1000));
  }
  if (power::updateSeconds == 900) assert(windows == 6);
  if (power::updateSeconds == 60) assert(windows == 35);
  assert(session.dashboard.mode == Screen::Stale);
  assert(session.climate.history[22] == 680 && session.climate.history[23] == 680);
}

void invalidRecords() {
  DashboardSession session, fresh;
  session.dashboard.toggleView(100);
  Movement movement;
  uint32_t offset = 0;
  deepSleep::Checkpoint record{};
  auto rejected = [&](uint64_t time, bool timer) {
    assert(!record.restore(fresh, movement, offset, 30, time, timer));
    assert(!offset && fresh.dashboard.view == View::Dashboard);
  };
  rejected(rtc, true);
  record.save(session, imu, 1000, rtc, 30000);
  record.image[0] ^= 1;
  rejected(rtc + 30010, true);
  record.save(session, imu, 1000, rtc, 30000);
  ++record.marker;
  record.checksum = record.digest();
  rejected(rtc + 30010, true);
  for (auto time : {rtc - 1, rtc + 100, rtc + 36000}) {
    record.save(session, imu, 1000, rtc, 30000);
    rejected(time, true);
  }
  record.save(session, {100, 0, true}, 1000, rtc, 30000);
  rejected(rtc + 10, false);  // no EXT0 armed
}

int main() {
  eligibility();
  wakeGesture(2, false);
  wakeGesture(3, true);
  timerAndBackoff();
  repeatedWakes();
  invalidRecords();
  std::puts("HUZZAH32 deep sleep and wake tests passed");
}
