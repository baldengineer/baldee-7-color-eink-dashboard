// Host test. Compile as C++17 without Arduino libraries.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <vector>
#include "../firmware/HAeInk/DashboardState.h"
#include "../firmware/HAeInk/FrameClimate.h"
#include "../firmware/HAeInk/Knocks.h"
#include "../firmware/HAeInk/Thermo.h"

// Simulate one latched bit, cleared only when TAP_SRC is read.
struct FakeWire {
  bool present = true;
  uint8_t device = 0x6a, wrongIds = 0;
  uint8_t address, reg, bytes, pending, registers[256]{}, nacks[256]{};
  unsigned attempts[256]{};
  std::vector<uint32_t> delays;
  void beginTransmission(uint8_t addr) { address = addr; bytes = 0; }
  void write(uint8_t data) {
    if (!bytes++) reg = data;
    else pending = data;
  }
  int endTransmission(bool = true) {
    ++attempts[reg];
    if (!present || address != device) return 2;
    if (nacks[reg]) {
      --nacks[reg];
      return 3;
    }
    if (bytes == 2) registers[reg] = pending;
    return 0;
  }
  int requestFrom(uint8_t addr, int count) {
    assert(addr == address && count == 1);
    return 1;
  }
  int read() {
    if (reg == 0x0f) {
      if (!wrongIds) return 0x6c;
      --wrongIds;
      return 0xff;
    }
    assert(reg == 0x1c);
    const auto source = registers[reg];
    registers[reg] = 0;
    return source;
  }
  void knock() { registers[0x1c] = 0x20; }
} testBus;
#if defined(ARDUINO_FEATHER_ESP32) || defined(ARDUINO_FEATHERS3NEO) || defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
auto& Wire = testBus;
#else
auto& Wire1 = testBus;
#endif
#if defined(ARDUINO_FEATHER_ESP32) || defined(ARDUINO_FEATHERS3NEO)
void delay(uint32_t ms) {
  assert(ms == 2 || ms == 5);
  testBus.delays.push_back(ms);
}
#endif
struct { void println(const char*) {} } Serial;
#include "../firmware/HAeInk/Movement.h"

void movementStartup() {
  Movement cold, failed;
#if HA_EINK_ESP32
  TapDiagnostics stats;
  cold.track(stats);
  failed.track(stats);
#endif

  // WHO_AM_I first NACKs, then returns a stale ID. Two different writes
  // also need retries, without replaying earlier settings.
  testBus = {};
  testBus.nacks[0x0f] = 1;
  testBus.wrongIds = 1;
  testBus.nacks[0x57] = 1;
  testBus.nacks[0x5e] = 2;
  testBus.knock();
  cold.poll(0);
#if HA_EINK_ESP32
  assert(cold.idle().address == 0x6a && cold.remainingMs(0) == 40);
  assert((testBus.delays == std::vector<uint32_t>{2, 5, 2, 2, 5}));
  assert(testBus.attempts[0x0f] == 3 && testBus.attempts[0x11] == 1);
  assert(testBus.attempts[0x57] == 2 && testBus.registers[0x57] == 5);
  assert(testBus.attempts[0x5e] == 3 && testBus.registers[0x5e] == 0x40);
  assert(testBus.attempts[0x1c] == 1 && !testBus.registers[0x1c]);
  assert(!stats.readErrors && !stats.readRecoveries && !stats.readFailures && !stats.taps);
#else
  assert(cold.remainingMs(0) == 30000 && testBus.attempts[0x0f] == 2);
  assert(!testBus.attempts[0x11]);
#endif

  // Exhausting one write must stop configuration before reading TAP_SRC.
  testBus = {};
  testBus.nacks[0x57] = 3;
  failed.poll(0);
  assert(!failed.idle().address && failed.remainingMs(29999) == 1);
  assert(testBus.attempts[0x57] == (HA_EINK_ESP32 ? 3 : 1));
  assert(!testBus.registers[0x57] && !testBus.attempts[0x58] && !testBus.attempts[0x1c]);
#if HA_EINK_ESP32
  assert((testBus.delays == std::vector<uint32_t>{2, 5}));
#endif

  // Recover at the alternate address on the normal 30 s re-probe.
  testBus = {};
  testBus.device = 0x6b;
  failed.poll(30000);
  assert(failed.idle().address == 0x6b && failed.remainingMs(30000) == 40);
  assert(testBus.attempts[0x0f] == (HA_EINK_ESP32 ? 4 : 2));
  assert(testBus.attempts[0x1c] == 1);  // valid zero clears the latch once
#if HA_EINK_ESP32
  assert(!stats.readErrors && !stats.readRecoveries && !stats.readFailures && !stats.taps);
#endif
  testBus = {};
}

void movementPolling() {
  constexpr uint32_t start = UINT32_MAX - 200;
  // Sweep all offsets of a first knock relative to the idle polling
  // deadline. The subsequent 250 ms knocks cross millis() rollover.
  for (int taps : {2, 3}) {
    for (uint32_t first = 1; first <= 40; ++first) {
      Movement movement;
      testBus.registers[0x11] = 0x60;  // another sketch left the gyro on
      assert(movement.remainingMs(start) == 0);
      assert(movement.poll(start) == Gesture::None);
      assert(testBus.registers[0x11] == 0 && testBus.registers[0x10] == 0x60);
      assert(testBus.registers[0x5e] == 0x40 && (testBus.registers[0x56] & 1));
      assert(movement.remainingMs(start) == 40);
      uint32_t next = first, elapsed = 0;
      Gesture result = Gesture::None;
      do {
        elapsed += movement.remainingMs(start + elapsed);
        if (next <= elapsed) {
          testBus.knock();
          next = next < first + 250 * (taps - 1) ? next + 250 : UINT32_MAX;
        }
        result = movement.poll(start + elapsed);
        if (movement.active()) assert(result == Gesture::None);
        assert(movement.remainingMs(start + elapsed) == (movement.active() ? 10U : 40U));
      } while (movement.active() && elapsed < 1200);
      assert(!movement.active() && next == UINT32_MAX);
      assert(result == (taps == 2 ? Gesture::None : Gesture::Triple));
    }
  }

  Movement movement;
  testBus.present = false;
  assert(movement.poll(start) == Gesture::None && movement.remainingMs(start) == 30000);
  testBus.present = true;
  assert(movement.poll(start + 29999) == Gesture::None);
  assert(movement.remainingMs(start + 29999) == 1);
  uint32_t now = start + 30000;
  assert(movement.poll(now) == Gesture::None && movement.remainingMs(now) == 40);
  testBus.knock();
  assert(movement.poll(now + 39) == Gesture::None && !movement.active());
  assert(movement.poll(now + 40) == Gesture::None && movement.active());
  testBus.knock();
  assert(movement.poll(now + 290) == Gesture::None && movement.active());
  // Discard the unfinished gesture and an ambiguous latch after a long
  // blocking operation. A fresh tap starts a new group.
  now += 20000;
  testBus.knock();
  assert(movement.poll(now) == Gesture::None && !movement.active());
  assert(movement.poll(now + 40) == Gesture::None && !movement.active());
  testBus.knock();
  assert(movement.poll(now + 80) == Gesture::None && movement.active());
  testBus.present = false;
  assert(movement.poll(now + 90) == Gesture::None && !movement.active());
  assert(movement.remainingMs(now + 90) == 30000);
}

void gestures() {
  Knocks knocks;
  constexpr uint32_t gap = Knocks::gapMs, debounce = Knocks::debounceMs;
  assert(knocks.update(0, true) == Gesture::None);
  assert(knocks.update(debounce - 1, true) == Gesture::None);  // ringing
  assert(knocks.update(debounce, true) == Gesture::None);
  assert(knocks.update(debounce + gap, false) == Gesture::None);
  assert(knocks.update(debounce + gap + 1, false) == Gesture::None);
  assert(!knocks.active());  // Two taps finish without requesting a redraw.

  // A third tap at the gap boundary still counts.
  assert(knocks.update(1100, true) == Gesture::None);
  assert(knocks.update(1300, true) == Gesture::None);
  assert(knocks.update(1300 + gap, true) == Gesture::None);
  assert(knocks.update(1300 + 2 * gap + 1, false) == Gesture::Triple);

  // A burst long enough to wrap a byte counter must not become a triple.
  for (int i = 0; i < 259; ++i)
    assert(knocks.update(3000 + i * debounce, true) == Gesture::None);
  assert(knocks.update(40000, false) == Gesture::None);

  // A late tap ends one group and starts the next, even across millis() wrap.
  assert(knocks.update(UINT32_MAX - 300, true) == Gesture::None);
  assert(knocks.update(UINT32_MAX - 100, true) == Gesture::None);
  assert(knocks.update(gap - 100, true) == Gesture::None);
  assert(knocks.update(550, true) == Gesture::None);
  assert(knocks.update(750, true) == Gesture::None);
  assert(knocks.update(1201, false) == Gesture::Triple);
  assert(knocks.update(1300, true) == Gesture::None);
  assert(knocks.update(1420, true) == Gesture::None);
  knocks.reset();
  assert(knocks.update(1540, true) == Gesture::None);
  assert(knocks.update(2000, false) == Gesture::None);
}

void manualRefresh() {
  static_assert(kManualGuardMs == 30000 && kGuardMs == 180000);
  // Check the refresh boundary offline, at startup and across millis() wrap.
  for (uint32_t sleep : {uint32_t(0), uint32_t(UINT32_MAX - 20000)}) {
    for (uint32_t age : {29999U, 30000U, 30001U}) {
      DashboardState d;
      if (sleep) d.displayed(sleep);
      const uint32_t now = sleep + age;
      const bool pulse = d.requestRefresh(now);
      assert(pulse == (age < kManualGuardMs));
      assert(d.mode == Screen::Waiting && d.manualPending());
      assert(d.remainingMs(now) == (pulse ? 1U : 0U));
      assert(d.due(now) == !pulse && d.due(now + 1));
      d.displayed(now + 19001);
      assert(!d.manualPending() && !d.due(now + 19001 + kGuardMs));
    }
  }

  DashboardState d;
  assert(d.mode == Screen::Waiting && !d.manualPending());
  assert(!d.due(kManualGuardMs) && d.remainingMs(kManualGuardMs) == 150000);
  assert(!d.due(kGuardMs - 1) && d.due(kGuardMs));
  d.displayed(kGuardMs);

  // Repeated requests share a single refresh without restarting the wait.
  const uint32_t sleep = kGuardMs;
  assert(d.requestRefresh(sleep + 1000));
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
  DashboardState manual = d;
  assert(!manual.requestRefresh(20000) && manual.due(20000));  // taps can already draw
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
  sample.ui.enabled = true;
  sample.ui.tiles[5] = Tile::Printer;
  sample.ui.printer = PrinterState::Printing;
  sample.ui.printMinutes = 48;
  assert(d.accept(sample, sample.ts, 0) == Verdict::Fresh);
  assert(d.requestRefresh(1000));
  assert(d.mode == Screen::Fresh && d.due(kManualGuardMs));
  assert(d.sample.ui.tiles[5] == Tile::Printer && d.sample.ui.printMinutes == 48);
  d.displayed(50000);

  // The next ETA follows the automatic interval after the manual frame.
  sample.ts += 200;
  sample.ui.printMinutes = 45;
  assert(d.accept(sample, sample.ts, 60000) == Verdict::Fresh);
  assert(!d.manualPending() && d.sample.ts == sample.ts);
  assert(d.sample.ui.tiles[5] == Tile::Printer && d.sample.ui.printMinutes == 45);
  assert(!d.due(80000) && !d.due(229999) && d.due(230000));
  d.displayed(250000);

  // A user refresh cannot extend the sample's lifetime.
  const uint32_t expiry = 60000 + kStaleSeconds * 1000;
  assert(!d.requestRefresh(expiry - 1));
  d.tick(expiry - 1);
  assert(d.mode == Screen::Fresh && d.due(expiry - 1));
  d.displayed(expiry - 1);
  d.tick(expiry);
  assert(d.mode == Screen::Stale && !d.manualPending());
  const uint32_t staleFrame = expiry - 1 + kGuardMs;
  assert(!d.due(staleFrame - 1) && d.due(staleFrame));
  d.displayed(staleFrame);
  assert(d.requestRefresh(staleFrame + 1000));
  assert(d.mode == Screen::Stale && d.manualPending());
  sample.ts += kStaleSeconds + kGuardMs / 1000;
  sample.ui.printMinutes = 7;
  assert(d.accept(sample, sample.ts, staleFrame + 3000) == Verdict::Fresh);
  assert(d.mode == Screen::Fresh && d.manualPending());
  assert(d.sample.ui.tiles[5] == Tile::Printer && d.sample.ui.printMinutes == 7);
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

void climateReadings() {
  FrameClimate c;
  assert(c.quarterDegreesC() == kUnknown && std::isnan(c.humidity));
  c.record(0, 0);
  assert(c.quarterDegreesC() == 0 && c.humidity == 0);
  c.record(-0.125f, 55);
  assert(c.quarterDegreesC() == -1);
  c.record(21.9f, 55);
  assert(c.quarterDegreesC() == 88);
  c.record(21.37f, 55);
  assert(c.quarterDegreesC() == 85 && c.celsius == 21.37f && c.humidity == 55);
  c.record(NAN, NAN);
  assert(c.quarterDegreesC() == kUnknown && std::isnan(c.humidity));
  c.record(NAN, 50);
  assert(c.quarterDegreesC() == kUnknown && c.humidity == 50);
  c.record(25, NAN);
  assert(c.quarterDegreesC() == 100 && std::isnan(c.humidity));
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

void interruptGestures() {
  testBus.present = true;
  for (int taps : {2, 3}) {
    Movement sensor;
    sensor.useInterrupt([] { return (testBus.registers[0x1c] & 0x20) != 0; });
    const uint32_t start = UINT32_MAX - 5000;
    assert(sensor.poll(start) == Gesture::None);
    assert(sensor.waitingForInterrupt() && sensor.remainingMs(start) == 60000);
    assert(sensor.remainingMs(start + 20000) == 40000);
    const uint32_t first = start + 52000;
    for (int ms = 0; ms <= (taps - 1) * 250 + 460; ms += 10) {
      if (ms % 250 == 0 && ms / 250 < taps) testBus.knock();
      assert(sensor.remainingMs(first + ms) == 0);
      const Gesture result = sensor.poll(first + ms);
      if (ms == (taps - 1) * 250 + 460) {
        assert(result == (taps == 2 ? Gesture::None : Gesture::Triple));
        assert(sensor.waitingForInterrupt() && sensor.remainingMs(first + ms) == 60000);
      } else {
        assert(result == Gesture::None && sensor.active());
        assert(sensor.remainingMs(first + ms) == 10);
      }
    }
  }

  Movement stuck;
  stuck.useInterrupt([] { return true; });
  stuck.poll(0);
  stuck.poll(1);
  assert(!stuck.waitingForInterrupt() && stuck.remainingMs(1) == 40);

#if HA_EINK_ESP32
  // A failed transaction can leave the latch asserted through the 30 s
  // offline interval. Reconfiguration must clear that stale tap exactly once.
  Movement restored;
  TapDiagnostics stats;
  restored.track(stats);
  restored.useInterrupt([] { return (testBus.registers[0x1c] & 0x20) != 0; });
  restored.poll(0);
  testBus.knock();
  testBus.present = false;
  assert(restored.poll(1000) == Gesture::None);
  assert(stats.readErrors == 3 && stats.readFailures == 1 && !stats.taps);
  testBus.present = true;
  assert(restored.remainingMs(30999) == 1 && !restored.waitingForInterrupt());
  assert(restored.poll(31000) == Gesture::None);
  assert(!testBus.registers[0x1c] && restored.waitingForInterrupt());
  assert(!stats.taps && !stats.readRecoveries && stats.readFailures == 1);
  testBus.knock();
  assert(restored.poll(32000) == Gesture::None && stats.taps == 1);
  testBus.knock();
  assert(restored.poll(32250) == Gesture::None);
  assert(restored.poll(32500) == Gesture::None);
  assert(restored.poll(32710) == Gesture::None && stats.taps == 2);
  assert(restored.waitingForInterrupt());
#endif
}

int main() {
  gestures();
  movementStartup();
  movementPolling();
  interruptGestures();
  manualRefresh();
  bootRecovery();
  sampleChanges();
  climateReadings();
  sensorSamples();
  std::puts("Modulino gesture, refresh and sensor tests passed.");
}
