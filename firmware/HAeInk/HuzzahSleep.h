#pragma once

#include <stddef.h>
#include <string.h>
#include <type_traits>
#include "DashboardSession.h"
#include "Movement.h"

namespace deepSleep {
constexpr uint32_t minimumMs = 5000;
constexpr bool enabled = HA_EINK_DEEP_SLEEP && power::sleepCpu && power::windowed;

inline bool eligible(const power::Schedule& schedule, uint32_t wait,
                     bool gesture, bool feedback, bool radioOff) {
  return enabled && radioOff && schedule.offline() && !gesture && !feedback &&
         wait >= minimumMs && wait <= power::thermoMs;
}

// The RTC section must not run constructors on wake (FrameClimate's
// constructor would erase the graph). Validate the bytes before restoring
// them into ordinary, already-constructed RAM objects.
struct Checkpoint {
  static constexpr uint32_t version = 0x48414509;  // HAE v9, snapshot temperatures in quarter degrees C
  uint64_t rtcMs;
  uint32_t marker, logicalMs, waitMs;
  Movement::Idle movement;
  uint8_t image[sizeof(DashboardSession)];
  uint32_t checksum;

  uint32_t digest() const {
    const auto* bytes = reinterpret_cast<const uint8_t*>(this);
    uint32_t hash = 2166136261UL;
    for (size_t i = 0; i < offsetof(Checkpoint, checksum); ++i)
      hash = (hash ^ bytes[i]) * 16777619UL;
    return hash;
  }

  void save(const DashboardSession& session, Movement::Idle sensor,
            uint32_t now, uint64_t rtc, uint32_t wait) {
    rtcMs = rtc;
    marker = version;
    logicalMs = now;
    waitMs = wait;
    movement = sensor;
    memcpy(image, &session, sizeof(session));
    checksum = digest();
  }

  bool restore(DashboardSession& session, Movement& sensor, uint32_t& offset,
               uint32_t bootMs, uint64_t rtc, bool timerWake) {
    if (marker != version || checksum != digest()) return false;
    marker = 0;  // single use, including a rejected time check
    // Measure the actual interval across the reset, including startup.
    // A tap can arrive at any point. Reject a lost or discontinuous clock.
    const uint64_t elapsed = rtc - rtcMs;
    if (!rtcMs || rtc < rtcMs || elapsed > waitMs + 5000 ||
        (timerWake && elapsed < waitMs / 2) ||
        (!timerWake && (!movement.interruptEnabled || !movement.address))) return false;
    memcpy(&session, image, sizeof(session));
    if (!timerWake) ++session.diagnostics.movement.int1Wakes;
    sensor.resume(movement);
    offset = logicalMs + uint32_t(elapsed) - bootMs;
    return true;
  }
};
static_assert(std::is_trivially_copyable<DashboardSession>::value, "RTC state must copy by value");
static_assert(std::is_trivial<Checkpoint>::value, "No RTC constructors");
}  // namespace deepSleep
