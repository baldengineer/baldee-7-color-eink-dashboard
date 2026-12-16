#pragma once

#include "RefreshHistory.h"
#ifdef ARDUINO_ARCH_ESP32
#include <nvs.h>
#endif

// One NVS integer holds the UTC upper bound and its CRC. Commit and verify
// a zero timestamp before touching the panel. An interrupted completion can
// then leave only that marker or the new time, never an older frame's time.
class HuzzahHistory {
 public:
  history::Status load(uint32_t& utc) {
    using history::Status;
    utc = 0;
    ready = started = false;
    nvs_handle_t handle;
    if (nvs_open("haeink", NVS_READWRITE, &handle) != ESP_OK) return Status::Error;
    uint64_t record;
    const auto result = nvs_get_u64(handle, key, &record);
    nvs_close(handle);
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) return Status::Error;
    ready = true;
    if (result == ESP_ERR_NVS_NOT_FOUND) return Status::Empty;
    const uint32_t bound = uint32_t(record);
    if (record != encode(bound)) return Status::Invalid;
    if (!bound) return Status::Incomplete;
    if (bound < kEarliestEpoch) return Status::Invalid;
    utc = bound;
    return Status::Valid;
  }

  bool startFrame() {
    started = ready && write(0);
    return started;
  }

  bool complete(uint32_t utc) {
    if (!started) return false;
    started = false;
    return utc >= kEarliestEpoch && write(utc);
  }

 private:
  static constexpr const char* key = "sleep_v1";
  bool ready = false, started = false;

  static uint64_t encode(uint32_t utc) {
    return (uint64_t(history::checksum(0, utc)) << 32) | utc;
  }

  static bool write(uint32_t utc) {
    nvs_handle_t handle;
    if (nvs_open("haeink", NVS_READWRITE, &handle) != ESP_OK) return false;
    const uint64_t record = encode(utc);
    uint64_t verify;
    const bool ok = nvs_set_u64(handle, key, record) == ESP_OK &&
                    nvs_commit(handle) == ESP_OK &&
                    nvs_get_u64(handle, key, &verify) == ESP_OK && verify == record;
    nvs_close(handle);
    return ok;
  }
};
