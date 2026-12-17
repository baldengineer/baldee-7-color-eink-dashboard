// C++17 host test. Model the single committed NVS key across reboots.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

using nvs_handle_t = uint32_t;
constexpr int NVS_READWRITE = 1, ESP_OK = 0, ESP_ERR_NVS_NOT_FOUND = 1;
enum class Failure { None, Open, Read, Set, Commit, Corrupt };
struct {
  bool open = false, exists = false;
  uint64_t staged = 0, committed = 0;
  Failure failure = Failure::None;
} nvs;

int nvs_open(const char* name, int mode, nvs_handle_t* handle) {
  assert(!nvs.open && !strcmp(name, "haeink") && mode == NVS_READWRITE);
  if (nvs.failure == Failure::Open) return -1;
  nvs.open = true;
  *handle = 1;
  return ESP_OK;
}

int nvs_set_u64(nvs_handle_t handle, const char* key, uint64_t value) {
  assert(nvs.open && handle == 1 && !strcmp(key, "sleep_v1"));
  if (nvs.failure == Failure::Set) return -1;
  nvs.staged = value;
  return ESP_OK;
}

int nvs_commit(nvs_handle_t handle) {
  assert(nvs.open && handle == 1);
  if (nvs.failure == Failure::Commit) return -1;
  nvs.exists = true;
  nvs.committed = nvs.staged;
  if (nvs.failure == Failure::Corrupt) nvs.committed ^= 1;
  return ESP_OK;
}

int nvs_get_u64(nvs_handle_t handle, const char* key, uint64_t* value) {
  assert(nvs.open && handle == 1 && !strcmp(key, "sleep_v1"));
  if (nvs.failure == Failure::Read) return -1;
  if (!nvs.exists) return ESP_ERR_NVS_NOT_FOUND;
  *value = nvs.committed;
  return ESP_OK;
}

void nvs_close(nvs_handle_t handle) {
  assert(nvs.open && handle == 1);
  nvs.open = false;
}

#include "../firmware/HAeInk/HuzzahHistory.h"
using history::Status;
constexpr uint32_t first = kEarliestEpoch + 3600;

void reboot(Status expected, uint32_t value = 0, bool battery = false) {
  nvs.failure = Failure::None;
  HuzzahHistory boot;
  uint32_t saved = UINT32_MAX;
  assert(boot.load(saved) == expected && saved == value && !nvs.open);
  assert(boot.batteryFrame() == battery);
  assert(!boot.complete(first));
}

int main() {
  HuzzahHistory log;
  uint32_t saved = UINT32_MAX;
  assert(!log.startFrame() && !log.complete(first));
  assert(log.load(saved) == Status::Empty && !saved);
  assert(log.startFrame() && log.complete(first));
  assert(!log.complete(first + 1));
  reboot(Status::Valid, first);
  for (int bit = 0; bit < 64; ++bit) {
    nvs.committed ^= uint64_t(1) << bit;
    reboot(Status::Invalid);
    nvs.committed ^= uint64_t(1) << bit;
  }
  for (auto failure : {Failure::Open, Failure::Read}) {
    nvs.failure = failure;
    saved = first;
    assert(log.load(saved) == Status::Error && !saved);
    assert(!log.startFrame());
    reboot(Status::Valid, first);
  }
  assert(log.load(saved) == Status::Valid && saved == first);
  for (auto failure : {Failure::Open, Failure::Set, Failure::Commit,
                       Failure::Read, Failure::Corrupt}) {
    nvs.failure = failure;
    assert(!log.startFrame() && !log.complete(first + 900));
    // No panel activity was authorized. The old record may still be intact.
    if (failure == Failure::Read) reboot(Status::Incomplete);
    else if (failure == Failure::Corrupt) reboot(Status::Invalid);
    else reboot(Status::Valid, first);

    assert(log.startFrame());
    reboot(Status::Incomplete);  // power lost during the draw
    nvs.failure = failure;
    assert(!log.complete(first + 900));
    // A failed readback after commit may leave a valid NEW completion.
    if (failure == Failure::Read) reboot(Status::Valid, first + 900);
    else if (failure == Failure::Corrupt) reboot(Status::Invalid);
    else reboot(Status::Incomplete);
    assert(log.startFrame() && log.complete(first));
  }
  assert(log.startFrame() && !log.complete(kEarliestEpoch - 1));
  reboot(Status::Incomplete);
  assert(log.startFrame() && log.complete(first + 1800));
  reboot(Status::Valid, first + 1800);
  // An icon persists even without a time sync. Its tag never grants rest
  // credit after a torn write, and a normal frame clears the tag.
  assert(log.startFrame() && log.complete(0, true));
  reboot(Status::Incomplete, 0, true);
  assert(log.startFrame());
  reboot(Status::Incomplete);
  assert(log.complete(first, true));
  reboot(Status::Valid, first, true);
  for (int bit = 0; bit < 64; ++bit) {
    nvs.committed ^= uint64_t(1) << bit;
    reboot(Status::Invalid);
    nvs.committed ^= uint64_t(1) << bit;
  }
  assert(log.startFrame() && log.complete(first + 3600));
  reboot(Status::Valid, first + 3600);
  std::puts("HUZZAH32 NVS history tests passed");
}
