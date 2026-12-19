#pragma once

#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "DashboardState.h"

namespace neoOta {
constexpr uint16_t defaultMv = 3600;
inline bool validMinimum(uint16_t mv) { return mv >= 3500 && mv <= 4200; }
inline bool enoughPower(bool usb, bool low, float volts, uint16_t minimumMv) {
  return !low && (usb || (validMinimum(minimumMv) && plausibleBatteryVoltage(volts) &&
                         volts >= minimumMv / 1000.0f));
}

// Decimal volts to integer millivolts. Reject partial parses, non-finite
// numbers and extra characters instead of accepting a truncated setting.
inline uint16_t parseMinimum(const char* value) {
  if (!strcmp(value, "default")) return defaultMv;
  if ((*value != '3' && *value != '4') || value[1] != '.' || !value[2]) return 0;
  uint16_t mv = (*value - '0') * 1000, place = 100;
  for (value += 2; *value; ++value, place /= 10) {
    if (!place || *value < '0' || *value > '9') return 0;
    mv += (*value - '0') * place;
  }
  return validMinimum(mv) ? mv : 0;
}

struct Console {
  enum Action { None, Replay, Query, Set, Invalid };
  char line[32]{};
  uint8_t used = 0;
  uint16_t mv = 0;

  Action read(char c) {
    if (!used && c == 'r') return Replay;  // preserve the single-byte command
    if (c != '\r' && c != '\n') {
      if (used < sizeof(line) - 1 && c >= ' ' && c <= '~') line[used++] = c;
      else used = sizeof(line);  // discard through the next line ending
      return None;
    }
    if (!used) return None;
    const auto n = used;
    used = 0;
    if (n == sizeof(line)) return Invalid;
    line[n] = 0;
    if (!strcmp(line, "ota min")) return Query;
    if (!strncmp(line, "ota min ", 8) && (mv = parseMinimum(line + 8))) return Set;
    return Invalid;
  }
};

inline bool footer(char (&out)[48], const tm& local) {
  const int hour = local.tm_hour % 12;
  int n = snprintf(out, sizeof(out), " (%d:%02d %s): Update In Progress",
                   hour ? hour : 12, local.tm_min, local.tm_hour < 12 ? "AM" : "PM");
  return n > 0 && size_t(n) < sizeof(out);
}

struct Request {
  char job[33]{};
  uint32_t build = 0, expires = 0;
  bool valid = false;
  bool sameAs(const Request& other) const {
    return valid && other.valid && build == other.build && expires == other.expires &&
           !strcmp(job, other.job);
  }
};

inline bool jobId(const char* s, size_t size) {
  if (!size || size > 32) return false;
  for (size_t i = 0; i < size; ++i) {
    char c = s[i];
    if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
        !(c >= '0' && c <= '9') && c != '-' && c != '_') return false;
  }
  return true;
}

// MQTT may dispatch before subscribe() returns or during a QoS 1 publish.
// Only the current connection can authorize an update.
struct Inbox {
  Request request{};
  bool changed = false;
  bool delivered = false;
  uint32_t openedMs = 0, lastCheck = 0;

  void receive(const char* data, size_t size, const char* device) {
    Request next;
    parse(next, data, size, device);
    // A QoS 1 retransmission can arrive during our own status publication.
    // It neither withdraws the current job nor consumes another attempt.
    if (!request.sameAs(next)) changed = true;
    request = next;
    delivered = true;
  }

  static void parse(Request& request, const char* data, size_t size, const char* device) {
    if (!size || size > 384 || memchr(data, 0, size)) return;
    JsonDocument doc;
    if (deserializeJson(doc, data, size, DeserializationOption::NestingLimit(2))) return;
    const JsonString job = doc["job"].as<JsonString>();
    if (!jobId(job.c_str(), job.size())) return;
    memcpy(request.job, job.c_str(), job.size());
    if (!doc["build"].is<uint32_t>()) return;
    request.build = doc["build"].as<uint32_t>();
    if (!doc["v"].is<uint32_t>() || doc["v"] != 1 || doc["device"] != device ||
        doc["board"] != "um_feathers3neo" ||
        !request.build || request.build > 2147483647 || !doc["expires"].is<uint32_t>()) return;
    request.expires = doc["expires"].as<uint32_t>();
    request.valid = true;
  }

  bool waiting(uint32_t now) const { return !delivered && now - openedMs < 120; }
};

// NVS stores a single job across resets. The broker owns the pending queue.
// Never resume a download from a persisted request.
enum class Phase : uint8_t { Idle, Retry, Starting, Testing, Confirmed, Failed, RolledBack };
struct Record {
  uint32_t version = 1;
  Request request{};
  Phase phase = Phase::Idle;
  uint8_t attempts = 0;
  uint8_t slot = 0;
  // Keep the old 32-bit screen selector in job_v1 for upgrades and rollback.
  uint32_t legacyView = 0;
  char reason[48]{};

  bool matches(const Request& next) const {
    return phase != Phase::Idle && !strcmp(request.job, next.job);
  }
  bool terminal() const {
    return phase == Phase::Confirmed || phase == Phase::Failed || phase == Phase::RolledBack;
  }
  const char* stage() const {
    switch (phase) {
      case Phase::Retry: return "deferred";
      case Phase::Starting: return "starting";
      case Phase::Testing: return "installing";
      case Phase::Confirmed: return "confirmed";
      case Phase::Failed: return "failed";
      case Phase::RolledBack: return "rolled_back";
      default: return "idle";
    }
  }
  Phase recovery(uint32_t running, uint8_t subtype, bool validated) const {
    if (phase == Phase::Starting) return Phase::Failed;
    if (phase != Phase::Testing) return phase;
    return validated && slot == subtype && request.build == running
               ? Phase::Confirmed : Phase::RolledBack;
  }
};

inline const char* reject(const Request& request, uint32_t running, uint32_t utc) {
  if (!request.valid) return "invalid_request";
  if (request.build <= running) return "not_newer";
  if (utc && utc >= request.expires) return "expired";
  return nullptr;
}
}  // namespace neoOta
