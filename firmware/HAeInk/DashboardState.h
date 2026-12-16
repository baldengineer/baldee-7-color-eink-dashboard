#pragma once

#include "Snapshot.h"

enum class Verdict { Unverified, Future, Older, Duplicate, Fresh, Stale };
constexpr uint32_t kStaleSeconds = 35 * 60;
constexpr uint32_t kGuardMs = 180000;
constexpr uint32_t kDayMs = 24UL * 60 * 60 * 1000;

class DashboardState {
 public:
  Snapshot sample{};
  Screen mode = Screen::Waiting;
  View view = View::Dashboard;

  void toggleView() {
    view = view == View::Dashboard ? View::Entries : View::Dashboard;
  }

  void requestRefresh() { pending = true; }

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
        pending = true;
      }
      return Verdict::Stale;
    }
    sample = next;
    mode = Screen::Fresh;
    receivedMs = nowMs;
    validForMs = (kStaleSeconds - age) * 1000UL;
    pending = true;
    return Verdict::Fresh;
  }

  void tick(uint32_t nowMs) {
    // Keep aging the sample even if Wi-Fi, NTP or MQTT goes away.
    if (mode == Screen::Fresh && nowMs - receivedMs >= validForMs) {
      mode = Screen::Stale;
      pending = true;
    }
  }

  bool due(uint32_t nowMs) const {
    const uint32_t elapsed = nowMs - sleptMs;
    return elapsed >= kGuardMs && (pending || view != shown || elapsed >= kDayMs);
  }

  void displayed(uint32_t nowMs) {
    sleptMs = nowMs;
    shown = view;
    pending = false;
  }

 private:
  View shown = View::Dashboard;
  uint32_t receivedMs = 0, validForMs = 0;
  uint32_t sleptMs = 0;  // apply the same guard on reset as after hibernation
  bool pending = true;   // show WAITING if the first sample never arrives
};
