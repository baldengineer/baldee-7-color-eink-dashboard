#pragma once

#include <initializer_list>
#include <stdint.h>
#include <string.h>
#include "Snapshot.h"

namespace history {

// The NTP packet and the elapsed time both lose fractional seconds. Also
// allow for the entire query, 2% local clock error and 1 s of server skew.
// Store an upper bound on sleep UTC. Never credit uncertain time as rest.
inline uint32_t sleepBound(uint32_t syncEpoch, uint32_t elapsedMs, uint32_t queryMs) {
  if (syncEpoch < kEarliestEpoch || elapsedMs >= 86400000UL || queryMs > 5000) return 0;
  const uint32_t span = elapsedMs + queryMs;
  const uint32_t seconds = (span + 979) / 980 + 2;
  return syncEpoch <= UINT32_MAX - seconds ? syncEpoch + seconds : 0;
}

// Apply at the instant of the first good NTP response. The server's
// whole-second transmit time may be up to one second ahead of UTC.
inline uint32_t safeAge(uint32_t latestSleep, uint32_t syncEpoch) {
  if (latestSleep < kEarliestEpoch || syncEpoch <= latestSleep) return 0;
  return syncEpoch - latestSleep - 1;
}

// Last two 1 KiB blocks of RA4M1 data flash. Starts and completions are
// independent so even an interrupted erase cannot expose an older frame.
constexpr uint32_t starts = 0x40101800, completions = 0x40101c00;
constexpr uint32_t blockSize = 1024;
struct Record {
  uint32_t utc;
  uint32_t crc;
};
constexpr uint32_t slots = blockSize / sizeof(Record);
constexpr uint32_t marker(uint32_t slot) { return 0x48530100UL | slot; }  // HS, v1, index

inline uint32_t checksum(uint32_t slot, uint32_t utc) {
  uint32_t crc = UINT32_MAX;
  for (uint32_t word : {marker(slot), utc}) {
    crc ^= word;
    for (int i = 0; i < 32; ++i)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320UL : 0);
  }
  return ~crc;
}

enum class Status { Empty, Incomplete, Invalid, Valid, Error };

template <class Flash>
class Log {
 public:
  explicit Log(Flash& device) : flash(device) {}

  Status load(uint32_t& utc) {
    utc = 0;
    uint32_t begun, finished;
    if (!used(starts, sizeof(uint32_t), begun) ||
        !used(completions, sizeof(Record), finished)) return Status::Error;
    next = begun > finished ? begun : finished;
    if (!next) return Status::Empty;
    // Never search backwards for an older valid record.
    if (begun != finished) return Status::Incomplete;
    const uint32_t slot = next - 1;
    uint32_t tag;
    Record record;
    flash.read(starts + slot * sizeof(tag), &tag, sizeof(tag));
    flash.read(completions + slot * sizeof(record), &record, sizeof(record));
    if (tag != marker(slot) || record.utc < kEarliestEpoch ||
        record.crc != checksum(slot, record.utc)) return Status::Invalid;
    utc = record.utc;
    return Status::Valid;
  }

  bool startFrame() {
    if (next > slots) return false;
    if (next == slots) {
      // Keep the newest start intact until *all* timestamps are gone.
      if (!erase(completions) || !erase(starts)) return false;
      next = 0;
    }
    const uint32_t tag = marker(next);
    if (!write(starts + next * sizeof(tag), tag)) return false;
    ++next;
    return true;
  }

  bool complete(uint32_t utc) {
    if (utc < kEarliestEpoch || !next || next > slots) return false;
    const uint32_t slot = next - 1;
    return write(completions + slot * sizeof(Record), Record{utc, checksum(slot, utc)});
  }

 private:
  Flash& flash;
  uint32_t next = slots + 1;

  // Search blank suffixes, not individual slots. Clockless frames leave
  // holes, and Renesas does not guarantee any particular erased byte value.
  bool used(uint32_t address, uint32_t stride, uint32_t& count) {
    uint32_t low = 0, high = slots;
    while (low < high) {
      const uint32_t mid = (low + high) / 2;
      bool blank;
      if (!flash.blank(address + mid * stride, (slots - mid) * stride, blank)) return false;
      if (blank) high = mid;
      else low = mid + 1;
    }
    count = low;
    return true;
  }

  bool erase(uint32_t address) {
    bool blank;
    return flash.erase(address) && flash.blank(address, blockSize, blank) && blank;
  }

  template <class T>
  bool write(uint32_t address, const T& value) {
    bool blank;
    if (!flash.blank(address, sizeof(T), blank) || !blank ||
        !flash.program(address, &value, sizeof(T)) ||
        !flash.blank(address, sizeof(T), blank) || blank) return false;
    T verify;
    flash.read(address, &verify, sizeof(T));
    return memcmp(&value, &verify, sizeof(T)) == 0;
  }
};
}  // namespace history
