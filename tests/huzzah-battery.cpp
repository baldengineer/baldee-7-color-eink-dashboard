// C++17 host test with calibrated millivolt samples in place of the ESP32 ADC.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#define ARDUINO_ARCH_ESP32 1
#if defined(ARDUINO_FEATHERS3NEO)
constexpr uint8_t VBAT_SENSE = 2, batteryPin = VBAT_SENSE;
constexpr unsigned expectedSamples = 4, expectedDelayMs = 250;
// 442k over 160k. 80 mV at this ADC is 301 mV at the battery.
constexpr uint32_t fullMv = 1116, lowMv = 957, highMv = 1010;
constexpr uint32_t minMv = 665, maxMv = 1196, maxSpreadMv = 79;
constexpr uint32_t emptyMv = 903, resumeMv = 931;
constexpr uint32_t dipMv = 776, secondDipMv = 779;
#else
constexpr uint8_t A13 = 35;
constexpr uint8_t batteryPin = A13;
constexpr unsigned expectedSamples = 16, expectedDelayMs = 1;
constexpr uint32_t fullMv = 2100, lowMv = 1800, highMv = 1900;
constexpr uint32_t minMv = 1250, maxMv = 2250, maxSpreadMv = 150;
constexpr uint32_t emptyMv = 1700, resumeMv = 1750;
constexpr uint32_t dipMv = 1460, secondDipMv = 1465;
#endif
uint32_t readings[expectedSamples];
unsigned calls = 0, delays = 0;

uint32_t analogReadMilliVolts(uint8_t pin) {
  assert(pin == batteryPin && calls < expectedSamples && delays == calls);
  return readings[calls++];
}

void delay(unsigned ms) {
  assert(ms == expectedDelayMs && calls == delays + 1);
  ++delays;
}

#include "../firmware/HAeInk/HuzzahBattery.h"
#include "../firmware/HAeInk/DashboardState.h"

void fillSamples(uint32_t mv) {
  calls = delays = 0;
  for (auto& sample : readings) sample = mv;
}

float readBurst(unsigned expectedCalls = expectedSamples) {
  const float volts = readBatteryVoltage();
  assert(calls == expectedCalls && delays == expectedCalls - 1);
  return volts;
}

void intermittentLow() {
  DashboardState state;
  fillSamples(fullMv);
  state.observeBattery(readBurst());
  for (unsigned i = 0; i < expectedSamples; ++i) {
    // Both levels are plausible. The spread check rejects the completed burst.
    fillSamples(fullMv);
    readings[i] = dipMv;
    state.observeBattery(readBurst());
    assert(isnan(state.batteryVoltage) && !state.batteryLow());

    // A zero from the ADC API aborts immediately, even on the first call.
    fillSamples(fullMv);
    readings[i] = 0;
    state.observeBattery(readBurst(i + 1));
    assert(isnan(state.batteryVoltage) && !state.batteryLow());
  }

  // If conversion 1 loads the divider for later conversions, the step
  // should fail the spread check. A subsequent all-low burst can pass.
  fillSamples(dipMv);
  readings[0] = fullMv;
  state.observeBattery(readBurst());
  assert(isnan(state.batteryVoltage) && !state.batteryLow());

  // A coherent low burst looks just like a genuinely depleted cell.
  for (auto mv : {dipMv, secondDipMv}) {
    fillSamples(mv);
    state.observeBattery(readBurst());
    assert(state.batteryLow());
    assert(roundf(state.batteryVoltage * 100) == (mv == dipMv ? 292 : 293));
  }
  // Identical conversions aren't required. This ramp has the same mean.
  fillSamples(dipMv);
  for (unsigned i = 0; i < expectedSamples; ++i)
    readings[i] = dipMv - (expectedSamples - 1) + 2 * i;
  state.observeBattery(readBurst());
  assert(roundf(state.batteryVoltage * 100) == 292 && state.batteryLow());

  fillSamples(fullMv);
  readings[expectedSamples / 2] = 0;
  state.observeBattery(readBurst(expectedSamples / 2 + 1));
  assert(isnan(state.batteryVoltage) && state.batteryLow());
  fillSamples(resumeMv - 1);
  state.observeBattery(readBurst());
  assert(state.batteryLow());
  fillSamples(resumeMv);
  state.observeBattery(readBurst());
  assert(!state.batteryLow());
}

void panelHold() {
  DashboardState d;
  const uint32_t start = UINT32_MAX - 100000;
  d.displayed(start);
  for (float volts : {NAN, 0.0f, 3.401f, 3.45f}) {
    d.observeBattery(volts);
    assert(!d.batteryLow() && !d.due(start + kGuardMs));
  }
  d.requestRefresh(start);
  assert(d.due(start + kManualGuardMs));
  d.observeBattery(3.4f);
  assert(d.batteryLow() && !d.manualPending() && !d.due(start + kManualGuardMs));
  assert(d.nextEventMs(start) == kGuardMs && d.due(start + kGuardMs));
  const uint32_t slept = start + kGuardMs + 20000;
  d.displayed(slept);
  for (float volts : {3.2f, 3.4f, 3.499f, NAN, 5.0f}) {
    d.observeBattery(volts);
    assert(d.batteryLow() && !d.due(slept + kDayMs));
    assert(d.nextEventMs(slept + kDayMs) == UINT32_MAX);
  }
  d.observeBattery(3.5f);
  assert(!d.batteryLow() && !d.due(slept + kGuardMs - 1));
  assert(d.due(slept + kGuardMs));  // no new snapshot needed
  d.observeBattery(3.39f);  // dipped again before the recovery frame
  assert(d.batteryLow() && !d.due(slept + kGuardMs));

  Snapshot fresh{};
  fresh.ts = kEarliestEpoch;
  assert(d.accept(fresh, fresh.ts, slept + kGuardMs) == Verdict::Fresh);
  assert(d.nextEventMs(slept + kGuardMs) == kStaleSeconds * 1000UL);
  assert(!d.due(slept + kGuardMs));
  d.tick(slept + kDayMs);
  assert(d.mode == Screen::Stale && !d.due(slept + kDayMs));
  d.observeBattery(3.51f);
  assert(!d.batteryLow() && d.due(slept + kDayMs));
  d.displayed(slept + kDayMs);
  assert(!d.due(slept + kDayMs + kGuardMs));

  DashboardState boot;
  boot.restoreBatteryFrame();
  boot.observeBattery(3.45f);
  assert(boot.batteryLow() && !boot.due(kDayMs));
  boot.observeBattery(3.5f);
  assert(!boot.due(kGuardMs - 1) && boot.due(kGuardMs));
}

int main() {
  panelHold();
  intermittentLow();
  // Check the adjacent ADC readings on either side of both thresholds.
  DashboardState state;
  for (auto mv : {emptyMv + 1, emptyMv, resumeMv - 1, resumeMv}) {
    fillSamples(mv);
    state.observeBattery(readBurst());
    assert(state.batteryLow() == (mv == emptyMv || mv == resumeMv - 1));
  }
  // Allow half an ADC millivolt of rounding, referred to the battery.
  fillSamples(fullMv);
  assert(fabsf(readBurst() - 4.2f) < 0.002f);
  fillSamples(lowMv);
  for (unsigned i = 0; i < expectedSamples / 2; ++i) readings[i] = highMv;
  assert(fabsf(readBurst() - 3.7f) < 0.002f);

  fillSamples(lowMv);
  readings[expectedSamples - 1] += maxSpreadMv;
  assert(isfinite(readBurst()));
  fillSamples(lowMv);
  readings[expectedSamples - 1] += maxSpreadMv + 1;  // Just beyond the 300 mV battery limit.
  assert(isnan(readBurst()));
  for (auto bad : {0u, minMv - 1, maxMv + 1, 3100u}) {
    fillSamples(bad);
    assert(isnan(readBurst(1)));
  }
  for (auto limit : {minMv, maxMv}) {
    fillSamples(limit);
    assert(isfinite(readBurst()));
    fillSamples(limit);
    readings[expectedSamples / 2] = limit == minMv ? minMv - 1 : maxMv + 1;
    assert(isnan(readBurst(expectedSamples / 2 + 1)));
  }
  std::puts("ESP32 battery voltage tests passed.");
}
