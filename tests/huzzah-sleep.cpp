// C++17 host checks with ArduinoJson 7 and -DARDUINO_FEATHER_ESP32 or -DARDUINO_FEATHERS3NEO.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

// A powered IMU remains at 0x6b. Reconfiguring it on wake would consume
// the first latched tap. Fail on any access except reading TAP_SRC.
struct {
  bool latched = false;
  unsigned failuresLeft = 0, requests = 0, waits = 0;
  void beginTransmission(uint8_t address) { assert(address == 0x6b); }
  void write(uint8_t value) { assert(value == 0x1c); }
  int endTransmission(bool stop = true) { assert(!stop); return 0; }
  int requestFrom(uint8_t address, int count) {
    assert(address == 0x6b && count == 1);
    ++requests;
    if (failuresLeft) {
      --failuresLeft;
      return 0;  // failed transfer leaves the IMU latch asserted
    }
    return count;
  }
  int read() {
    const int source = latched ? 0x20 : 0;
    latched = false;
    return source;
  }
} Wire;
void delay(uint32_t ms) {
  assert(Wire.latched && Wire.waits < 2 && Wire.requests == Wire.waits + 1);
  assert(ms == (Wire.waits ? 5U : 2U));
  ++Wire.waits;
}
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

void wakeGesture(int taps, bool timer, unsigned failures = 0) {
  DashboardSession before;
  Snapshot sample{};
  sample.ts = 1800000000;
  sample.outdoor = -1;  // -1/4 C
  sample.rooms[2][0] = 55;  // 13 3/4 C
  sample.garageCentiF = 5675;
  sample.ui.enabled = true;
  sample.ui.tiles[1] = Tile::Precip;
  sample.ui.tiles[5] = Tile::Printer;
  sample.ui.printer = PrinterState::Printing;
  sample.ui.printMinutes = 48;
  sample.ui.step = 1;
  sample.ui.hours = 6;
  strcpy(sample.ui.precip, "6-9 PM");
  sample.garageLit = true;
  strcpy(sample.footer, "Rain expected after 5 PM");
  strcpy(sample.week, "....RT.");
  sample.weekday = 3;
  strcpy(sample.shortDate, "Dec 16");
  assert(before.dashboard.accept(sample, sample.ts, 500) == Verdict::Fresh);
  before.dashboard.displayed(1000);
  before.schedule.sleep(1000, sample.ts, 0, sample.ts);
  const uint32_t window = before.schedule.waitMs(1000);
  before.climate.record(25, 55);
  before.thermoSampled = true;
  before.lastThermo = before.syncedAt = before.discoveredAt = 1000;
  before.epoch = sample.ts;
  before.discoveryPending = false;
  before.diagnostics.tick(1000, Screen::Fresh);
  before.diagnostics.refreshed(sample.ts, 19500);
  strcpy(before.diagnostics.resetReason, "Brownout");

  deepSleep::Checkpoint record{};
  record.save(before, imu, 1000, rtc, 30000);
  const uint32_t elapsed = timer ? 30120 : 3210;
  DashboardSession after;
  Movement movement;
  movement.useInterrupt([] { return Wire.latched; });
  Wire = {};
  Wire.latched = true;  // also possible when the timer wins
  Wire.failuresLeft = failures;
  uint32_t offset = 0;
  assert(record.restore(after, movement, offset, 60, rtc + elapsed, timer));
  assert(!strcmp(after.diagnostics.resetReason, "Brownout"));
  auto& stats = after.diagnostics.movement;
  movement.track(stats);
  assert(stats.int1Wakes == (timer ? 0U : 1U));
  const uint32_t now = offset + 60;
  assert(now == 1000 + elapsed);
  assert(after.schedule.waitMs(now) == window - elapsed);
  assert(after.dashboard.mode == Screen::Fresh && !after.dashboard.due(now));
  assert(after.dashboard.sample.outdoor == -1 && after.dashboard.sample.rooms[2][0] == 55);
  assert(after.dashboard.sample.garageLit);
  assert(after.dashboard.garage.centiF[24] == 5675);
  assert(after.dashboard.sample.ui.enabled && after.dashboard.sample.ui.tiles[1] == Tile::Precip);
  assert(after.dashboard.sample.ui.tiles[5] == Tile::Printer &&
         after.dashboard.sample.ui.printMinutes == 48);
  assert(!strcmp(after.dashboard.sample.ui.precip, "6-9 PM"));
  assert(!strcmp(after.dashboard.sample.footer, "Rain expected after 5 PM"));
  assert(!strcmp(after.dashboard.sample.week, "....RT.") && after.dashboard.sample.weekday == 3);
  assert(!strcmp(after.dashboard.sample.shortDate, "Dec 16"));
  assert(after.dashboard.accept(sample, sample.ts, now) == Verdict::Duplicate);
  assert(after.climate.celsius == 25 && after.climate.humidity == 55);
  assert(after.thermoSampled && after.lastThermo == 1000);
  assert(after.epoch == sample.ts && after.syncedAt == 1000 && !after.discoveryPending);
  after.diagnostics.tick(now, after.dashboard.mode);
  char payload[Diagnostics::stateSize];
  assert(after.diagnostics.state(payload, NAN, -62, 100000));
  assert(strstr(payload, timer ? "\"uptime_s\":31" : "\"uptime_s\":4"));
  assert(strstr(payload, "\"refresh_ms\":19500"));
  assert(movement.remainingMs(now) == 0);
  // The physical interval includes startup. The first poll is 60 ms into it.
  const int end = (taps - 1) * 250 + 460;
  for (int ms = 60; ms <= end; ms += 10) {
    if (ms % 250 == 0 && ms / 250 < taps) Wire.latched = true;
    const Gesture result = movement.poll(offset + ms);
    if (ms == 60) {
      assert(Wire.requests == failures + 1 && Wire.waits == failures);
      assert(stats.taps == 1 && stats.readErrors == failures);
      assert(stats.readRecoveries == (failures ? 1U : 0U) && !stats.readFailures);
    }
    assert(!Wire.latched);
    if (ms == end) {
      assert(result == (taps == 2 ? Gesture::None : Gesture::Triple));
      if (result == Gesture::Triple)
        assert(after.dashboard.requestRefresh(offset + ms) == !timer);
    } else assert(result == Gesture::None && movement.active());
  }
  assert(after.dashboard.manualPending() == (taps == 3));
  assert(after.dashboard.due(offset + end) == (taps == 3 && timer));
  if (!timer) assert(after.dashboard.due(31000) == (taps == 3));
  assert(stats.taps == unsigned(taps) && movement.waitingForInterrupt());

  // A timer wake retains the counters and does not count another INT1 wake.
  record.save(after, movement.idle(), offset + end, rtc + elapsed + end - 60, 10000);
  DashboardSession next;
  Movement resumed;
  resumed.useInterrupt([] { return Wire.latched; });
  assert(record.restore(next, resumed, offset, 60, rtc + elapsed + end + 10000, true));
  assert(next.dashboard.manualPending() == (taps == 3));
  assert(next.dashboard.sample.ui.tiles[5] == Tile::Printer &&
         next.dashboard.sample.ui.printMinutes == 48);
  const auto& saved = next.diagnostics.movement;
  assert(saved.int1Wakes == stats.int1Wakes && saved.taps == unsigned(taps));
  assert(saved.readErrors == failures && saved.readRecoveries == (failures ? 1U : 0U));
  assert(saved.readFailures == 0 && resumed.waitingForInterrupt());
}

void exhaustedRetries() {
  deepSleep::Checkpoint record{};
  record.save(DashboardSession{}, imu, 1000, rtc, 30000);
  DashboardSession after;
  Movement movement;
  movement.useInterrupt([] { return Wire.latched; });
  Wire = {};
  Wire.latched = true;
  Wire.failuresLeft = 3;
  uint32_t offset = 0;
  assert(record.restore(after, movement, offset, 60, rtc + 3210, false));
  auto& stats = after.diagnostics.movement;
  movement.track(stats);
  const uint32_t now = offset + 60;
  assert(movement.poll(now) == Gesture::None);
  assert(Wire.requests == 3 && Wire.waits == 2 && Wire.latched);
  assert(stats.int1Wakes == 1 && stats.readErrors == 3 && stats.readFailures == 1);
  assert(!stats.readRecoveries && !stats.taps && !movement.active());
  assert(!movement.idle().address && !movement.waitingForInterrupt());
  assert(movement.remainingMs(now) == 30000 && movement.remainingMs(now + 30000) == 0);
  Wire = {};
}

void timerAndBackoff() {
  DashboardSession session;
  constexpr uint32_t now = UINT32_MAX - 1250;
  session.schedule.failure(now);
  session.diagnostics.fault = true;
  session.savedSleep = kEarliestEpoch;
  session.triedAt = now;
  session.dashboard.station = {{192, 168, 10, 42}, {2, 3, 4, 5, 6, 7}};
  session.dashboard.failure = Outage::NoHomeAssistant;
  session.dashboard.displayed(now);
  assert(session.dashboard.requestRefresh(now));
  deepSleep::Checkpoint record{};
  record.save(session, {now, 0, true}, now, 8000, 5000);  // clock before NTP
  DashboardSession after;
  Movement missing;
  uint32_t offset = 0;
  assert(record.restore(after, missing, offset, 70, 13100, true));
  const uint32_t wake = offset + 70;
  assert(wake == now + 5100);
  assert(after.schedule.phase == power::Phase::Backoff && !after.schedule.waitMs(wake));
  assert(after.dashboard.failure == Outage::NoHomeAssistant);
  assert(after.dashboard.station.sameAs(session.dashboard.station));
  after.schedule.failure(wake);
  assert(after.schedule.waitMs(wake) == 10000);
  assert(missing.remainingMs(wake) == 24900 && !missing.waitingForInterrupt());
  assert(after.dashboard.manualPending() && after.dashboard.remainingMs(wake) == 24900);
  assert(after.diagnostics.fault && after.savedSleep == kEarliestEpoch && after.triedAt == now);
  assert(!record.restore(after, missing, offset, 70, 13100, true));  // single use
}

// Run a whole freshness interval. Quarter-hour check-ins also retry a late
// publisher at :45 and +120 s. Duplicates must not reset expiry.
void repeatedWakes(bool batteryLow, bool paused = false) {
  DashboardSession session;
  Snapshot sample{};
  sample.ts = 1800000000;
  sample.paused = paused;
  assert(session.dashboard.accept(sample, sample.ts, 0) == Verdict::Fresh);
  if (batteryLow) session.dashboard.observeBattery(3.4f);
  session.dashboard.displayed(0);
  session.schedule.sleep(0, sample.ts + power::offsetSeconds, 0, sample.ts, paused);
  session.climate.record(20, 45);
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
    assert(session.dashboard.paused() == paused);
    now = offset + 120;
    assert(sensor.remainingMs(now) == nextThermo - now);
    assert(sensor.poll(now) == Gesture::None);
    saved = sensor.idle();
    if (session.schedule.canRun(now, false, false)) {
      ++windows;
      assert(session.dashboard.accept(sample, sample.ts + now / 1000, now) == Verdict::Duplicate);
      session.schedule.sleep(now, sample.ts + power::offsetSeconds + now / 1000, 0,
                             sample.ts, session.dashboard.paused());
    }
    if (now == nextThermo) {
      session.climate.record(21, 50);
      nextThermo += 60000;
    }
    session.dashboard.tick(now);
    session.dashboard.observeBattery(3.45f);
    assert(session.dashboard.batteryLow() == batteryLow);
    assert(session.dashboard.due(now) == (!batteryLow && !paused && now == kStaleSeconds * 1000));
  }
  if (paused) {
    assert(windows == kStaleSeconds / power::pausedSeconds);
    assert(session.dashboard.mode == Screen::Fresh);
    sample.paused = false;
    sample.ts += now / 1000;
    assert(session.dashboard.accept(sample, sample.ts, now) == Verdict::Fresh);
    assert(!session.dashboard.paused() && session.dashboard.due(now));
    return;
  }
  if (power::updateSeconds == 900) assert(windows == 6);
  if (power::updateSeconds == 60) assert(windows == 35);
  assert(session.dashboard.mode == Screen::Stale);
  session.dashboard.observeBattery(3.5f);
  assert(session.dashboard.due(now));
  assert(session.climate.celsius == 21 && session.climate.humidity == 50);
}

void invalidRecords() {
  DashboardSession session, fresh;
  assert(session.dashboard.requestRefresh(100));
  Movement movement;
  uint32_t offset = 0;
  deepSleep::Checkpoint record{};
  auto rejected = [&](uint64_t time, bool timer) {
    assert(!record.restore(fresh, movement, offset, 30, time, timer));
    assert(!offset && !fresh.dashboard.manualPending());
    assert(!fresh.diagnostics.movement.int1Wakes);
  };
  rejected(rtc, true);
  record.save(session, imu, 1000, rtc, 30000);
  record.image[0] ^= 1;
  rejected(rtc + 30010, true);
  record.save(session, imu, 1000, rtc, 30000);
  record.marker = 0x4841450E;  // v14 still stored a selected screen and frame history.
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
  wakeGesture(2, false, 1);
  wakeGesture(2, false, 2);
  wakeGesture(2, true);
  wakeGesture(3, false);
  wakeGesture(3, true);
  exhaustedRetries();
  timerAndBackoff();
  repeatedWakes(false);
  repeatedWakes(true);
  repeatedWakes(false, true);
  invalidRecords();
  std::puts("ESP32 deep sleep, tap retry and wake tests passed");
}
