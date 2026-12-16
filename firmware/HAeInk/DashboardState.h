#pragma once

#include "Snapshot.h"

enum class Verdict { Unverified, Future, Older, Duplicate, Fresh, Stale };
constexpr uint32_t kStaleSeconds = 35 * 60;
constexpr uint32_t kGuardMs = 180000;
constexpr uint32_t kManualGuardMs = 30000;
constexpr uint32_t kDayMs = 24UL * 60 * 60 * 1000;

class DashboardState {
 public:
  Snapshot sample{};
  Screen mode = Screen::Waiting;
  View view = View::Dashboard;

  // Return true only when this gesture merits a "queued" matrix pulse.
  bool toggleView(uint32_t nowMs) {
    view = view == View::Dashboard ? View::Entries : View::Dashboard;
    return view != shown && remainingMs(nowMs) > 0;
  }

  bool requestRefresh(uint32_t nowMs) {
    redrawRequested = true;
    return remainingMs(nowMs) > 0;
  }

  bool manualPending() const { return redrawRequested || view != shown; }

  void recover(uint32_t nowMs, uint32_t elapsedSafeSeconds) {
    if (!canRecover) return;
    canRecover = false;
    // The age at synchronization includes uptime. Only credit time before
    // boot, capped before multiplication to handle arbitrarily old records.
    const uint32_t ageMs = elapsedSafeSeconds >= kGuardMs / 1000
                               ? kGuardMs : elapsedSafeSeconds * 1000UL;
    if (ageMs > nowMs) bootCreditMs = ageMs - nowMs;
  }

  Verdict accept(const Snapshot& next, uint32_t epoch, uint32_t nowMs) {
    if (epoch < kEarliestEpoch) return Verdict::Unverified;
    if (next.ts > epoch && next.ts - epoch > 60) return Verdict::Future;
    if (next.ts < sample.ts) return Verdict::Older;
    if (next.ts == sample.ts) return Verdict::Duplicate;

    const uint32_t age = next.ts < epoch ? epoch - next.ts : 0;
    if (age >= kStaleSeconds) {
      // A cold start can still identify the last known sample. Never let
      // expired replays replace an existing sample or prompt more flashes.
      if (!sample.ts) {
        sample = next;
        mode = Screen::Stale;
        automaticPending = true;
      }
      return Verdict::Stale;
    }
    sample = next;
    mode = Screen::Fresh;
    receivedMs = nowMs;
    validForMs = (kStaleSeconds - age) * 1000UL;
    automaticPending = true;
    return Verdict::Fresh;
  }

  void tick(uint32_t nowMs) {
    // Keep aging the sample even if Wi-Fi, NTP or MQTT goes away.
    if (mode == Screen::Fresh && nowMs - receivedMs >= validForMs) {
      mode = Screen::Stale;
      automaticPending = true;
    }
  }

  uint32_t remainingMs(uint32_t nowMs) const {
    const bool manual = manualPending();
    if (!manual && !automaticPending) return 0;
    const uint32_t guard = manual ? kManualGuardMs : kGuardMs;
    const uint32_t elapsed = nowMs - sleptMs;
    if (elapsed >= guard) return 0;
    const uint32_t remaining = guard - elapsed;
    // Allow retained MQTT data to arrive before drawing a waiting screen.
    if (!manual && mode == Screen::Waiting) return remaining;
    return remaining > bootCreditMs ? remaining - bootCreditMs : 0;
  }

  bool due(uint32_t nowMs) const {
    return nowMs - sleptMs >= kDayMs ||
           ((automaticPending || manualPending()) && remainingMs(nowMs) == 0);
  }

  // Include expiry even when nothing is queued. The panel may be the next
  // wake source if the Movement module is absent and the radio is off.
  uint32_t nextEventMs(uint32_t nowMs) const {
    if (due(nowMs)) return 0;
    uint32_t wait = kDayMs - (nowMs - sleptMs);
    if (automaticPending || manualPending()) {
      const uint32_t guard = remainingMs(nowMs);
      if (guard < wait) wait = guard;
    }
    if (mode == Screen::Fresh) {
      const uint32_t age = nowMs - receivedMs;
      if (age >= validForMs) return 0;
      if (validForMs - age < wait) wait = validForMs - age;
    }
    return wait;
  }

  void displayed(uint32_t nowMs) {
    sleptMs = nowMs;
    shown = view;
    automaticPending = false;
    redrawRequested = false;
    canRecover = false;
    bootCreditMs = 0;
  }

 private:
  View shown = View::Dashboard;
  uint32_t receivedMs = 0, validForMs = 0;
  uint32_t sleptMs = 0, bootCreditMs = 0;
  bool canRecover = true;
  bool automaticPending = true;  // show WAITING if the first sample never arrives
  bool redrawRequested = false;
};
