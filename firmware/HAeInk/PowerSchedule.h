#pragma once

#include <initializer_list>
#include "PowerConfig.h"

namespace power {
inline uint32_t remaining(uint32_t now, uint32_t start, uint32_t duration) {
  const uint32_t elapsed = now - start;
  return elapsed < duration ? duration - elapsed : 0;
}

inline uint32_t earlier(uint32_t a, uint32_t b) { return a < b ? a : b; }

// Use UTC only to choose the next slot. Once armed, all waits use elapsed
// milliseconds, including association, backoff and the display guards.
inline uint32_t nextWindowMs(uint32_t utc, uint32_t fractionMs, uint32_t sample,
                             uint32_t period = updateSeconds, bool paused = false) {
  if (!utc) return paused ? period * 1000UL : clockRetryMs;
  const uint32_t phase = utc % publishSeconds;
  uint32_t seconds = (period + offsetSeconds - utc % period) % period;
  if (!seconds) seconds = period;
  // Avoid an immediate second connection after boot, serial replay or a
  // clock correction unless there is a new quarter to collect.
  if (seconds < 10 && phase + seconds < publishSeconds && (paused || sample >= utc - phase))
    seconds += period;
  // A retained pause can span many quarters with no new publication.
  if (!paused && period > 60 && sample < utc - phase) {
    // A late publisher, missing retained message or old replay. Spend at
    // most two extra windows per quarter. Minute polling already retries.
    for (uint32_t retry : {45U, 120U}) {
      if (phase < retry) seconds = earlier(seconds, retry - phase);
    }
  }
  return seconds * 1000UL - fractionMs;
}

enum class Phase { Idle, Joining, Receiving, Disconnecting, Backoff };

class Schedule {
 public:
  Phase phase = Phase::Idle;
  bool received = false, replay = false;

  bool offline() const { return phase == Phase::Idle || phase == Phase::Backoff; }

  uint32_t waitMs(uint32_t now) const {
    if (replay && (offline() || phase == Phase::Receiving)) return 0;
    return remaining(now, armedAt, wait);
  }

  bool canRun(uint32_t now, bool gestureActive, bool manualDue) const {
    // Finish an active gesture before any potentially blocking modem call.
    // An eligible manual frame also takes priority over a new association.
    return !gestureActive && !(manualDue && offline()) && !waitMs(now);
  }

  void join(uint32_t now) {
    replay = received = false;
    transition(Phase::Joining, now, 0);
  }

  void interruptJoin(uint32_t now) { transition(Phase::Idle, now, 0); }

  bool joinExpired(uint32_t now) const { return now - started >= joinMs; }

  void subscribed(uint32_t now) {
    // A retained callback can run inside subscribe() or a QoS 1 publish.
    transition(Phase::Receiving, now, 0);
  }

  bool finished(uint32_t now, uint32_t utc, uint32_t sample, bool paused = false) const {
    if (now - started >= receiveMs) return true;
    // Give an old retained replay a short chance to be superseded live.
    return received && (paused || !utc || sample >= utc - utc % publishSeconds ||
                        utc % publishSeconds > 120);
  }

  bool waitForSnapshot(uint32_t now, uint32_t utc, uint32_t sample, bool manualDue,
                       bool paused = false) {
    if (finished(now, utc, sample, paused)) return false;
    // After DISCONNECT and the frame, resume an interrupted window
    // immediately instead of skipping a potentially new retained sample.
    if (manualDue) replay = true;
    else checkAgain(now);
    return !manualDue;
  }

  void checkAgain(uint32_t now) {
    armedAt = now;
    wait = phase == Phase::Joining ? earlier(200, remaining(now, started, joinMs)) : 40;
  }

  void success() { retryMs = 0; }

  void disconnect(uint32_t now) {
    // Let TCP deliver the graceful MQTT DISCONNECT before radio shutdown.
    transition(Phase::Disconnecting, now, disconnectMs);
  }

  void sleep(uint32_t now, uint32_t utc, uint32_t fractionMs, uint32_t sample,
             bool paused = false) {
    const uint32_t period = paused ? pausedSeconds : updateSeconds;
    transition(Phase::Idle, now, nextWindowMs(utc, fractionMs, sample, period, paused));
  }

  void failure(uint32_t now, bool paused = false) {
    replay = false;
    retryMs = retryMs ? earlier(maxRetryMs, retryMs * 2) : 5000;
    transition(Phase::Backoff, now, paused ? pausedSeconds * 1000UL : retryMs);
  }

 private:
  uint32_t started = 0, armedAt = 0, wait = 0, retryMs = 0;

  void transition(Phase next, uint32_t now, uint32_t delayMs) {
    phase = next;
    started = armedAt = now;
    wait = delayMs;
  }
};
}  // namespace power
