// C++17 host checks for the two warning screens and panel scheduling.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../firmware/HAeInk/DashboardState.h"

constexpr StationAddress address{{192, 168, 0, 42}, {0x02, 0x00, 0x1a, 0xb0, 0xfc, 0x09}};

void addresses() {
  char ip[16], mac[18];
  address.format(ip, mac);
  assert(!strcmp(ip, "192.168.0.42") && !strcmp(mac, "02:00:1A:B0:FC:09"));
  StationAddress wide{{192, 168, 100, 250}, {}};
  wide.format(ip, mac);
  assert(!strcmp(ip, "192.168.100.250") && !strcmp(mac, "Unavailable"));
  const uint8_t missing[6]{};
  assert(wide.updateMAC(address.mac) && !wide.updateMAC(missing));
  wide.format(ip, mac);
  assert(!strcmp(mac, "02:00:1A:B0:FC:09"));
}

void bootAndRetry() {
  DashboardState d;
  d.failure = Outage::NoWiFi;
  assert(d.outage() == Outage::NoWiFi);
  assert(!d.due(kGuardMs - 1) && d.due(kGuardMs));
  d.displayed(kGuardMs);
  assert(!d.due(2 * kGuardMs));
  d.station = address;
  d.failure = Outage::NoHomeAssistant;
  assert(d.outage() == Outage::NoHomeAssistant && d.due(2 * kGuardMs));
  d.displayed(2 * kGuardMs);
  // MQTT is reachable but there is no verified snapshot yet.
  d.failure = Outage::None;
  assert(d.outage() == Outage::NoHomeAssistant && !d.due(3 * kGuardMs));
  d.station.ip[3]++;
  assert(d.due(3 * kGuardMs));
  d.displayed(3 * kGuardMs);
  Snapshot s{};
  s.ts = kEarliestEpoch;
  assert(d.accept(s, s.ts, 3 * kGuardMs) == Verdict::Fresh);
  assert(d.outage() == Outage::None && d.due(4 * kGuardMs));
}

void outageAndRecovery() {
  DashboardState d;
  d.station = address;
  Snapshot s{};
  s.ts = kEarliestEpoch;
  s.ui.enabled = true;
  s.ui.tiles[5] = Tile::Printer;
  s.ui.printer = PrinterState::Printing;
  s.ui.printMinutes = 48;
  assert(d.accept(s, s.ts, 0) == Verdict::Fresh);
  d.displayed(0);
  d.failure = Outage::NoWiFi;
  assert(d.nextEventMs(1000) == kGuardMs - 1000);
  d.failure = Outage::None;  // recovered before the panel could draw
  assert(!d.due(kGuardMs));
  d.failure = Outage::NoHomeAssistant;
  assert(d.due(kGuardMs) && d.mode == Screen::Fresh);
  d.displayed(kGuardMs);
  assert(!d.due(2 * kGuardMs));
  assert(d.accept(s, s.ts + 300, 300000) == Verdict::Duplicate);
  d.failure = Outage::None;
  assert(d.outage() == Outage::None && d.sample.ui.enabled);
  assert(d.sample.ui.tiles[5] == Tile::Printer && d.sample.ui.printMinutes == 48);
  assert(!d.due(2 * kGuardMs - 1) && d.due(2 * kGuardMs));
  d.displayed(2 * kGuardMs);

  // A retained replay cannot extend freshness or mask a Wi-Fi outage.
  constexpr uint32_t expiry = kStaleSeconds * 1000;
  d.tick(expiry - 1);
  assert(d.outage() == Outage::None);
  d.failure = Outage::NoWiFi;
  d.displayed(expiry - 1);
  d.tick(expiry);
  assert(d.mode == Screen::Stale && d.outage() == Outage::NoWiFi);
  assert(!d.due(expiry + kGuardMs));
  d.failure = Outage::None;
  assert(d.outage() == Outage::NoHomeAssistant && d.due(expiry + kGuardMs));
  d.displayed(expiry + kGuardMs);
  assert(d.accept(s, s.ts + kStaleSeconds, expiry + kGuardMs) == Verdict::Duplicate);
  assert(!d.due(expiry + 2 * kGuardMs));
  s.ts += kStaleSeconds + 400;
  assert(d.accept(s, s.ts, expiry + 400000) == Verdict::Fresh);
  assert(d.outage() == Outage::None && d.due(expiry + 400000));
}

void staleAndHolds() {
  DashboardState d;
  d.station = address;
  Snapshot s{};
  s.ts = kEarliestEpoch;
  assert(d.accept(s, s.ts + kStaleSeconds, 0) == Verdict::Stale);
  assert(d.outage() == Outage::NoHomeAssistant);
  d.displayed(kGuardMs);
  d.observeBattery(3.4f);
  assert(d.due(2 * kGuardMs));
  d.displayed(2 * kGuardMs);
  d.failure = Outage::NoWiFi;
  assert(!d.due(kDayMs));
  d.observeBattery(3.5f);
  assert(d.due(kDayMs));
  s.paused = true;
  s.ts++;
  assert(d.accept(s, s.ts, kDayMs) == Verdict::Fresh);
  assert(d.paused() && !d.due(2 * kDayMs));
}

int main() {
  addresses();
  bootAndRetry();
  outageAndRecovery();
  staleAndHolds();
  std::puts("Outage display, station address and recovery tests passed");
}
