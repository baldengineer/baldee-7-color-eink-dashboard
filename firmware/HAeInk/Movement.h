#pragma once

#include "ModulinoBus.h"
#include "Knocks.h"
#include "PowerConfig.h"
#if HA_EINK_ESP32
#include "TapDiagnostics.h"
#endif

// Modulino Movement, LSM6DSOX. Use its tap engine instead of trying to
// sample a short impact in the comparatively slow Wi-Fi loop.
class Movement {
 public:
#if HA_EINK_ESP32
  void track(TapDiagnostics& counters) { stats = &counters; }
#endif
  // A null input keeps the original two-wire sensor polling behavior.
  void useInterrupt(bool (*asserted)()) { interruptHigh = asserted; }
  bool waitingForInterrupt() const { return interruptHigh && address && !active(); }
  bool active() const { return knocks.active(); }

  // During deep sleep the IMU stays powered. Resume the idle probe/health
  // deadline and address, never a function pointer or an unfinished group.
  // This lets poll() read the latched TAP_SRC before configure() can clear it.
  struct Idle {
    uint32_t lastPoll;
    uint8_t address;
    bool interruptEnabled;
  };
  Idle idle() const { return {lastPoll, address, interruptHigh != nullptr}; }
  void resume(const Idle& saved) {
    lastPoll = saved.lastPoll;
    address = saved.address;
    probed = true;
    if (!saved.interruptEnabled) interruptHigh = nullptr;
  }

  uint32_t remainingMs(uint32_t now) const {
    if (!probed) return 0;
    if (waitingForInterrupt() && interruptHigh()) return 0;
    // Check an idle interrupt-driven sensor once a minute for disconnects.
    // Poll rapidly during the group to resolve subsequent knocks and silence.
    const uint32_t interval = !address ? 30000 : active() ? 10 : interruptHigh ? 60000 : 40;
    const uint32_t elapsed = now - lastPoll;
    return elapsed < interval ? interval - elapsed : 0;
  }

  Gesture poll(uint32_t now) {
    if (remainingMs(now)) return Gesture::None;
    const uint32_t elapsed = now - lastPoll;
    lastPoll = now;
    if (!address) {
      if (configure()) Serial.println("Modulino Movement ready");
      else if (!probed) Serial.println("Modulino Movement unavailable");
      probed = true;
      return Gesture::None;
    }
    const bool wokeOnTap = waitingForInterrupt() && interruptHigh();
    uint8_t source;
    if (!readTapSource(source)) {
      address = 0;
      knocks.reset();
      Serial.println("Modulino Movement disconnected");
      return Gesture::None;
    }
#if HA_EINK_ESP32
    if (stats && (source & 0x20)) ++stats->taps;
#endif
    if (wokeOnTap && !(source & 0x20) && interruptHigh()) {
      // A stuck high line must not keep the CPU awake indefinitely.
      interruptHigh = nullptr;
      Serial.println("Movement INT1 stuck high. Falling back to polling.");
    }
    // The first latched tap after a long sleep starts a new group.
    // An interrupted group cannot be reconstructed from one latched bit.
    if (!wokeOnTap && elapsed > Knocks::gapMs) {
      knocks.reset();
      return Gesture::None;
    }
    return knocks.update(now, (source & 0x20) != 0);  // SINGLE_TAP
  }

 private:
  bool (*interruptHigh)() = nullptr;
  Knocks knocks;
  uint32_t lastPoll = 0;
  uint8_t address = 0;
  bool probed = false;
#if HA_EINK_ESP32
  TapDiagnostics* stats = nullptr;
#endif

  // Retry a single operation. Only TAP_SRC transfers belong in the tap counters.
  template <typename Transfer>
  bool withRetries(Transfer transfer, bool tapRead = false) {
    if (transfer()) return true;
#if HA_EINK_ESP32
    auto* counters = tapRead ? stats : nullptr;
    if (counters) ++counters->readErrors;
    static constexpr uint8_t backoffMs[] = {2, 5};
    for (uint8_t wait : backoffMs) {
      delay(wait);
      if (transfer()) {
        if (counters) ++counters->readRecoveries;
        return true;
      }
      if (counters) ++counters->readErrors;
    }
    if (counters) ++counters->readFailures;
#else
    (void)tapRead;
#endif
    return false;
  }

  bool readTapSource(uint8_t& source) {
    // TAP_SRC is read-to-clear. A valid zero ends retries, too.
    return withRetries([&] { return readRegister(0x1c, source); }, true);
  }

  bool readRegister(uint8_t reg, uint8_t& value) {
    modulinoWire.beginTransmission(address);
    modulinoWire.write(reg);
    if (modulinoWire.endTransmission(false) != 0 || modulinoWire.requestFrom(address, uint8_t(1)) != 1)
      return false;
    const int data = modulinoWire.read();
    if (data < 0) return false;
    value = uint8_t(data);
    return true;
  }

  bool configure() {
    uint8_t value;
    for (address = 0x6a; address <= 0x6b; ++address) {
      // Confirm WHO_AM_I before writing anything at this address.
      if (withRetries([&] { return readRegister(0x0f, value) && value == 0x6c; })) break;
    }
    if (address > 0x6b) {
      address = 0;
      return false;
    }

    // ST AN5272 sections 5.1 and 5.5.4. Latching requires routing to
    // INT1 even when operating in polling mode with only Qwiic connected.
    constexpr uint8_t threshold = 5;  // 62.5 mg/step at +/-2 g, lower is more sensitive
    static const uint8_t settings[][2] = {
      {0x11, 0x00},       // CTRL2_G: explicitly power down gyro after a warm reset
      {0x10, 0x60},       // CTRL1_XL: 417 Hz minimum recommended for taps, +/-2 g
      {0x56, 0x4f},       // TAP_CFG0: all axes, latched, clear on read
      {0x57, threshold},  // TAP_CFG1: X
      {0x58, 0x80 | threshold},  // TAP_CFG2: Y, enable basic interrupts
      {0x59, threshold},  // TAP_THS_6D: Z
      {0x5a, 0x06},       // INT_DUR2: 38 ms shock, 9.6 ms quiet
      {0x5b, 0x00},       // WAKE_UP_THS: detect individual taps
      {0x5e, 0x40},       // MD1_CFG: single tap on INT1
    };
    for (const auto& setting : settings) {
      const auto writeSetting = [&] {
        modulinoWire.beginTransmission(address);
        modulinoWire.write(setting[0]);
        modulinoWire.write(setting[1]);
        return modulinoWire.endTransmission() == 0;
      };
      if (!withRetries(writeSetting)) {
        address = 0;
        return false;
      }
    }
    if (!readTapSource(value)) address = 0;
    return address != 0;
  }
};
