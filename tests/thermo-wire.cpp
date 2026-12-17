// C++17 host test for Thermo detection on Arduino ESP32 3.3.11.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

using Bytes = std::vector<uint8_t>;
using Writes = std::vector<Bytes>;  // each entry starts with the address

struct FakeWire {
  uint8_t present = 0;
  Bytes reply;
  Writes writes{};
  unsigned elapsedMs = 0, requests = 0, index = 0;
  bool timeout = false, rejectCommand = false;

  void beginTransmission(uint8_t address) { writes.push_back({address}); }
  void write(uint8_t byte) { writes.back().push_back(byte); }
  uint8_t endTransmission() {
    const auto& tx = writes.back();
    if (timeout) return 5;
    if (tx.front() == present && !(rejectCommand && tx.size() > 1)) return 0;
    // A missing device returns 2 on an address probe, 4 on a data write.
    return tx.size() == 1 ? 2 : 4;
  }

  size_t requestFrom(uint8_t address, size_t count) {
    assert(address == present && requests == 0);
    assert(count == (address == 0x45 ? 6 : 4));
    assert(elapsedMs >= (address == 0x45 ? 16u : 34u));
    ++requests;
    return reply.size();
  }
  int read() {
    assert(requests == 1 && index < reply.size());
    return reply[index++];
  }
} modulinoWire;

void delay(unsigned ms) { modulinoWire.elapsedMs += ms; }

#define ARDUINO_ARCH_ESP32 1
#define ARDUINO_FEATHERS3NEO 1
#define THERMO_WIRE_TEST 1
#include "../firmware/HAeInk/Thermo.h"

int main() {
  Thermo thermo;
  float celsius = NAN, humidity = NAN;
  const Bytes hs{0x20, 0x00, 0x80, 0x03};
  const Bytes gxht{0x66, 0x66, 0x93, 0x80, 0x00, 0xa2};
  const Writes hsSequence{{0x45}, {0x44}};
  const Writes gxhtSequence{{0x45}, {0x45, 0x24, 0x00}};

  // Regression: a command sent directly to the absent 0x45 used to skip 0x44.
  modulinoWire = {0x44, hs};
  assert(thermo.read(celsius, humidity));
  assert(thermo.address() == 0x44);
  assert(modulinoWire.writes == hsSequence && modulinoWire.index == 4);
  assert(std::fabs(celsius - 42.505) < 0.001 && std::fabs(humidity - 50.003) < 0.001);

  // Unplug the module, then attach a different revision without resetting.
  modulinoWire = {};
  assert(!thermo.read(celsius, humidity));
  assert(thermo.address() == 0);
  assert(modulinoWire.writes == hsSequence && !modulinoWire.requests);
  modulinoWire = {0x45, gxht};
  assert(thermo.read(celsius, humidity));
  assert(thermo.address() == 0x45);
  assert(modulinoWire.writes == gxhtSequence && modulinoWire.index == 6);
  assert(std::fabs(celsius - 25) < 0.001 && std::fabs(humidity - 50.001) < 0.001);

  // Neither a bus timeout nor a failed command after an ACK implies an HS3003.
  modulinoWire = {0x45, gxht};
  modulinoWire.timeout = true;
  assert(!thermo.read(celsius, humidity));
  assert(modulinoWire.writes == Writes{{0x45}} && !modulinoWire.requests);
  modulinoWire = {0x45, gxht};
  modulinoWire.rejectCommand = true;
  assert(!thermo.read(celsius, humidity));
  assert(modulinoWire.writes == gxhtSequence && !modulinoWire.requests);

  for (const auto& device : {FakeWire{0x44, hs}, FakeWire{0x45, gxht}}) {
    modulinoWire = device;
    modulinoWire.reply.pop_back();
    assert(!thermo.read(celsius, humidity));
    assert(thermo.address() == device.present);
    assert(modulinoWire.requests == 1 && modulinoWire.index == 0);

    modulinoWire = device;
    modulinoWire.reply[0] ^= 0x40;  // stale HS status or bad GXHT CRC
    assert(!thermo.read(celsius, humidity));
    assert(modulinoWire.index == device.reply.size());
  }
  std::puts("Thermo I2C detection and read tests passed.");
}
