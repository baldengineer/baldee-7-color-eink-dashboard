#pragma once

#include "RefreshHistory.h"
#ifdef ARDUINO_ARCH_ESP32
#include <nvs.h>
#endif

// One NVS integer holds the UTC upper bound and a frame-specific CRC. Commit and verify
// a zero timestamp before touching the panel. An interrupted completion can
// then leave only that marker or the new time, never an older frame's time.
class HuzzahHistory {
 public:
  history::Status load(uint32_t& utc) {
    using history::Status;
    utc = 0;
    ready = started = batteryShown = false;
    nvs_handle_t handle;
    if (nvs_open("haeink", NVS_READWRITE, &handle) != ESP_OK) return Status::Error;
    uint64_t record;
    const auto result = nvs_get_u64(handle, key, &record);
    nvs_close(handle);
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) return Status::Error;
    ready = true;
    if (result == ESP_ERR_NVS_NOT_FOUND) return Status::Empty;
    const uint32_t bound = uint32_t(record);
    if (bound && bound < kEarliestEpoch) return Status::Invalid;
    batteryShown = record == encode(bound, true);
    if (!batteryShown && record != encode(bound, false)) return Status::Invalid;
    if (!bound) return Status::Incomplete;
    utc = bound;
    return Status::Valid;
  }

  bool batteryFrame() const { return batteryShown; }

  bool startFrame() {
    started = ready && write(0, false);
    return started;
  }

  bool complete(uint32_t utc, bool battery = false) {
    if (!started) return false;
    started = false;
    // Even an undated icon must survive a reset. A zero bound still gives
    // no rest credit, and the battery tag distinguishes it from a start.
    return (utc >= kEarliestEpoch || (!utc && battery)) && write(utc, battery);
  }

 private:
  static constexpr const char* key = "sleep_v1";
  bool ready = false, started = false, batteryShown = false;

  static uint64_t encode(uint32_t utc, bool battery) {
    // Tag zero preserves existing sleep_v1 records. Older firmware treats
    // a new battery tag as invalid and conservatively uses full boot waits.
    return (uint64_t(history::checksum(battery ? 1 : 0, utc)) << 32) | utc;
  }

  static bool write(uint32_t utc, bool battery) {
    nvs_handle_t handle;
    if (nvs_open("haeink", NVS_READWRITE, &handle) != ESP_OK) return false;
    const uint64_t record = encode(utc, battery);
    uint64_t verify;
    const bool ok = nvs_set_u64(handle, key, record) == ESP_OK &&
                    nvs_commit(handle) == ESP_OK &&
                    nvs_get_u64(handle, key, &verify) == ESP_OK && verify == record;
    nvs_close(handle);
    return ok;
  }
};
