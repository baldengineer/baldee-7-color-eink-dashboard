#pragma once

#include "RefreshHistory.h"

// The last two words of the ESP8266's RTC user memory survive warm resets.
// Keep the start marker out of flash and away from the OTA command area.
class Huzzah8266History {
 public:
  history::Status load(uint32_t& utc) {
    using history::Status;
    started = false;
    utc = 0;
    if (ESP.getResetInfoPtr()->reason == REASON_DEFAULT_RST) return Status::Empty;
    uint32_t record[2];
    if (!ESP.rtcUserMemoryRead(offset, record, sizeof(record))) return Status::Error;
    if (record[1] != history::checksum(0, record[0])) return Status::Invalid;
    if (!record[0]) return Status::Incomplete;
    if (record[0] < kEarliestEpoch) return Status::Invalid;
    utc = record[0];
    return Status::Valid;
  }

  bool startFrame() {
    started = write(0);
    return started;
  }

  bool complete(uint32_t utc) {
    if (!started) return false;
    started = false;
    return utc >= kEarliestEpoch && write(utc);
  }

 private:
  static constexpr uint32_t offset = 126;  // word offset, byte 504 of 512
  bool started = false;

  static bool write(uint32_t utc) {
    uint32_t record[] = {utc, history::checksum(0, utc)};
    uint32_t verify[2];
    return ESP.rtcUserMemoryWrite(offset, record, sizeof(record)) &&
           ESP.rtcUserMemoryRead(offset, verify, sizeof(verify)) &&
           memcmp(record, verify, sizeof(record)) == 0;
  }
};
