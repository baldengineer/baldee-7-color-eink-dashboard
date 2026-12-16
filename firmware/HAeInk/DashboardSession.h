#pragma once

#include "PowerSchedule.h"
#include "Diagnostics.h"
#include "FrameClimate.h"

// Values that live between check-ins. Keep drivers, connections, credentials
// and callbacks out of this object. On HUZZAH32 it crosses deep-sleep resets.
struct DashboardSession {
  power::Schedule schedule;
  DashboardState dashboard;
  Diagnostics diagnostics{};
  FrameClimate climate;
  uint32_t savedSleep = 0;
  uint32_t epoch = 0, syncedAt = 0, queryMs = 0, triedAt = 0;
  uint32_t discoveredAt = 0, lastThermo = 0;
  bool discoveryPending = true, thermoSampled = false;
};
