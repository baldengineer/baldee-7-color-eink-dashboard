#pragma once

#include "NeoOtaPolicy.h"
#ifdef ARDUINO
#include <nvs.h>
#endif

namespace neoOta {
// Independent keys so a configuration change cannot invalidate the journal
// or the panel's sleep_v1 marker. NVS protects blobs with its own CRC.
struct Store {
  Record record{};
  uint16_t minimumMv = defaultMv;
  bool healthy = false;

  bool begin() {
    nvs_handle_t h;
    if (nvs_open("neo_ota", NVS_READWRITE, &h) != ESP_OK) return false;
    size_t n = sizeof(record);
    auto status = nvs_get_blob(h, "job_v1", &record, &n);
    bool ok = status == ESP_ERR_NVS_NOT_FOUND ||
              (status == ESP_OK && n == sizeof(record) && record.version == 1 &&
               record.phase <= Phase::RolledBack && record.legacyView <= 1 &&
               !record.request.job[32] && !record.reason[sizeof(record.reason) - 1]);
    status = nvs_get_u16(h, "min_mv", &minimumMv);
    nvs_close(h);
    healthy = ok && (status == ESP_ERR_NVS_NOT_FOUND ||
                     (status == ESP_OK && validMinimum(minimumMv)));
    return healthy;
  }

  bool setMinimum(uint16_t mv) {
    if (!healthy || !validMinimum(mv)) return false;
    if (minimumMv == mv) return true;
    nvs_handle_t h;
    if (nvs_open("neo_ota", NVS_READWRITE, &h) != ESP_OK) return false;
    uint16_t verify;
    const bool ok = nvs_set_u16(h, "min_mv", mv) == ESP_OK && nvs_commit(h) == ESP_OK &&
                    nvs_get_u16(h, "min_mv", &verify) == ESP_OK && verify == mv;
    nvs_close(h);
    if (ok) minimumMv = mv;
    else healthy = false;
    return ok;
  }

  bool save(Record next, Phase phase, const char* reason) {
    next.phase = phase;
    next.legacyView = 0;
    snprintf(next.reason, sizeof(next.reason), "%s", reason);
    nvs_handle_t h;
    if (!healthy || nvs_open("neo_ota", NVS_READWRITE, &h) != ESP_OK) {
      healthy = false;
      return false;
    }
    Record verify;
    size_t n = sizeof(verify);
    healthy = nvs_set_blob(h, "job_v1", &next, n) == ESP_OK && nvs_commit(h) == ESP_OK &&
              nvs_get_blob(h, "job_v1", &verify, &n) == ESP_OK && n == sizeof(next) &&
              memcmp(&next, &verify, n) == 0;
    nvs_close(h);
    if (healthy) record = next;
    return healthy;
  }
};
}  // namespace neoOta
