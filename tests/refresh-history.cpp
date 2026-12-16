// C++17 host test. Simulate power cuts after individual programmed/erased bytes.
#include <cassert>
#include <cstdio>
#include "../firmware/HAeInk/RefreshHistory.h"
#include "../firmware/HAeInk/DashboardState.h"

using namespace history;
constexpr uint32_t first = kEarliestEpoch + 1000;

struct FakeFlash {
  uint8_t bytes[2 * blockSize]{};
  bool occupied[2 * blockSize]{};
  int budget = -1;
  int erases = 0;
  bool reverse = false, failCheck = false, corruptWrite = false;

  bool blank(uint32_t address, uint32_t size, bool& result) {
    assert(address >= starts && size && address + size <= starts + sizeof(bytes));
    if (failCheck) return false;
    result = true;
    for (uint32_t i = 0; i < size; ++i)
      if (occupied[address - starts + i]) result = false;
    return true;
  }

  void read(uint32_t address, void* dest, uint32_t size) {
    memcpy(dest, bytes + (address - starts), size);
  }

  bool program(uint32_t address, const void* src, uint32_t size) {
    for (uint32_t i = 0; i < size; ++i) {
      if (!budget) return false;
      --budget;
      const uint32_t index = address - starts + i;
      assert(!occupied[index]);
      bytes[index] = static_cast<const uint8_t*>(src)[i];
      occupied[index] = true;
    }
    if (corruptWrite) bytes[address - starts] ^= 1;
    return true;
  }

  bool erase(uint32_t address) {
    assert(address == completions || address == starts);
    ++erases;
    for (uint32_t i = 0; i < blockSize; ++i) {
      if (!budget) return false;
      --budget;
      const uint32_t index = address - starts + (reverse ? blockSize - 1 - i : i);
      bytes[index] = 0;  // erased cells need not read back as 0xff
      occupied[index] = false;
    }
    return true;
  }
};

uint32_t restart(FakeFlash& flash) {
  Log<FakeFlash> log(flash);
  uint32_t saved = UINT32_MAX;
  const auto status = log.load(saved);
  assert(status != Status::Error && (status == Status::Valid) == (saved != 0));
  return saved;
}

void interruptedFrames() {
  FakeFlash before;
  Log<FakeFlash> log(before);
  uint32_t saved;
  assert(log.load(saved) == Status::Empty && saved == 0);
  assert(log.startFrame() && log.complete(first));
  assert(restart(before) == first);

  for (int cut = 0; cut <= 12; ++cut) {
    FakeFlash flash = before;
    Log<FakeFlash> next(flash);
    assert(next.load(saved) == Status::Valid);
    flash.budget = cut;
    if (next.startFrame()) {
      // This includes power loss in showFrame, a BUSY fault and an
      // offline frame without UTC. None may expose the previous sleep.
      assert(restart(flash) == 0);
      const bool ok = next.complete(first + 900);
      assert(ok == (cut == 12));
      assert(restart(flash) == (ok ? first + 900 : 0));
    } else {
      // No panel activity was authorized.
      assert(cut < 4 && restart(flash) == (cut ? 0 : first));
    }
    flash.budget = -1;
    Log<FakeFlash> recovered(flash);
    assert(recovered.load(saved) != Status::Error);
    assert(recovered.startFrame() && recovered.complete(first + 1800));
    assert(restart(flash) == first + 1800);
  }

  // A later valid completion must be discoverable after clockless holes.
  for (int i = 0; i < 12; ++i) {
    assert(log.startFrame() && !log.complete(0));
    assert(restart(before) == 0);
  }
  assert(log.startFrame() && log.complete(first + 9999));
  assert(restart(before) == first + 9999);
  assert(before.erase(completions));  // standalone DisplayTest
  assert(restart(before) == 0);
}

void recycle() {
  FakeFlash full;
  Log<FakeFlash> log(full);
  uint32_t saved;
  assert(log.load(saved) == Status::Empty);
  for (uint32_t i = 0; i < slots; ++i)
    assert(log.startFrame() && log.complete(first + i));
  assert(full.erases == 0);
  const uint32_t newest = first + slots - 1;
  assert(restart(full) == newest);
  for (bool reverse : {false, true}) {
    for (int cut = 0; cut <= int(2 * blockSize + 4); ++cut) {
      FakeFlash flash = full;
      flash.reverse = reverse;
      flash.budget = cut;
      Log<FakeFlash> next(flash);
      assert(next.load(saved) == Status::Valid);
      const bool started = next.startFrame();
      const auto value = restart(flash);
      assert(value == 0 || (!started && value == newest));
    }
  }
  assert(log.startFrame() && full.erases == 2 && !restart(full));
  assert(log.complete(first + slots) && restart(full) == first + slots);
}

void faults() {
  FakeFlash flash;
  Log<FakeFlash> log(flash);
  uint32_t saved;
  flash.failCheck = true;
  assert(log.load(saved) == Status::Error && !log.startFrame());
  flash.failCheck = false;
  assert(log.load(saved) == Status::Empty);
  assert(log.startFrame() && log.complete(first));
  for (auto index : {0U, 1U, blockSize, blockSize + 4}) {
    flash.bytes[index] ^= 1;
    assert(restart(flash) == 0);
    flash.bytes[index] ^= 1;
  }
  flash.corruptWrite = true;
  assert(!log.startFrame() && !restart(flash));
  Log<FakeFlash> next(flash);
  assert(next.load(saved) == Status::Incomplete);
  flash.corruptWrite = false;
  assert(next.startFrame());
  flash.corruptWrite = true;
  assert(!next.complete(first + 900) && !restart(flash));
}

void clocks() {
  assert(!sleepBound(0, 1000, 50));
  assert(!sleepBound(first, kDayMs, 50));
  assert(!sleepBound(first, 100, 5001));
  assert(sleepBound(first, 49000000, 0) == first + 50002);
  assert(!sleepBound(UINT32_MAX, 100, 50));
  assert(!safeAge(first, 0) && !safeAge(0, first) && !safeAge(first + 1, first));
  for (uint32_t age : {29999U, 30000U, 30001U, 179999U, 180000U, 180001U}) {
    const uint32_t bound = sleepBound(first, age, 150);
    assert(bound >= first + (age + 150 + 999) / 1000 + 2);
    assert(safeAge(bound, bound + 30) == 29);
    assert(safeAge(bound, bound + 31) == 30);
  }
  DashboardState dashboard;
  Snapshot sample{};
  sample.ts = first + 100;
  // Last sleep about 60 s before boot. Sync at uptime 20 s.
  const uint32_t saved = sleepBound(first, 20000, 150);
  dashboard.recover(20000, safeAge(saved, sample.ts));
  assert(!dashboard.due(20000));
  assert(dashboard.accept(sample, sample.ts, 20000) == Verdict::Fresh);
  assert(dashboard.remainingMs(20000) == 104000);
  assert(!dashboard.requestRefresh(20000) && dashboard.due(20000));

  // Repeated resets without a frame neither consume the record nor
  // accumulate extra credit. Each new boot recovers from the same sleep.
  FakeFlash flash;
  Log<FakeFlash> log(flash);
  uint32_t unused;
  assert(log.load(unused) == Status::Empty);
  assert(log.startFrame() && log.complete(saved));
  for (uint32_t elapsed : {10U, 29U, 31U, 179U, 181U, 600U}) {
    DashboardState boot;
    sample.ts = saved + elapsed;
    boot.recover(2000, safeAge(restart(flash), sample.ts));
    assert(!boot.due(2000));  // WAITING needs the full automatic wait
    assert(boot.accept(sample, sample.ts, 2000) == Verdict::Fresh);
    assert(boot.due(2000) == (elapsed >= 181));
    assert(boot.requestRefresh(2000) == (elapsed < 31));
  }
}

int main() {
  interruptedFrames();
  recycle();
  faults();
  clocks();
  std::puts("Refresh history, clock and power-cut tests passed");
}
