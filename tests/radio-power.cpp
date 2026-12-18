// C++17 host test. Model the WiFiS3/bridge command boundary only.
#include <cassert>
#include <cstdio>
#include <string>

constexpr unsigned MODEM_TIMEOUT = 10000;
constexpr int WL_CONNECTED = 3;

struct {
  bool beginned = false, available = true;
  bool writeOk = true, readOk = true;
  std::string mode = "0";
  unsigned timeoutMs = MODEM_TIMEOUT;
  unsigned writes = 0, queries = 0;

  void begin() { beginned = available; }
  void timeout(unsigned ms) { timeoutMs = ms; }
  bool write(const std::string& prompt, std::string& response, const std::string& command) {
    assert(beginned && timeoutMs > 0 && timeoutMs < MODEM_TIMEOUT);
    assert(prompt == "+WIFIMODE:");
    if (command == "AT+WIFIMODE=0\r\n") {
      ++writes;
      return writeOk;
    }
    assert(command == "AT+WIFIMODE?\r\n");
    ++queries;
    response = mode;
    return readOk;
  }
} modem;

struct IPAddress {
  int last;
  IPAddress(int, int, int, int last) : last(last) {}
  bool operator==(IPAddress other) const { return last == other.last; }
};

struct {
  bool associated = false, address = false;
  unsigned timeoutMs = 10000;
  unsigned starts = 0, leaves = 0;

  void setTimeout(unsigned ms) { timeoutMs = ms; }
  int begin(const std::string& ssid, const std::string& pass) {
    assert(modem.beginned && !timeoutMs && ssid == "test" && pass == "pass");
    ++starts;
    return 4;  // WL_CONNECT_FAILED when the association poll is skipped
  }
  int status() const { return associated ? WL_CONNECTED : 0; }
  IPAddress localIP() const {
    assert(associated);
    return IPAddress(0, 0, 0, address ? 1 : 0);
  }
  void disconnect() {
    ++leaves;
    associated = address = false;
  }
} WiFi;

#include "../firmware/HAeInk/RadioPower.h"

int main() {
  modem.available = false;
  radio::start("test", "pass");
  assert(!WiFi.starts && !radio::ready() && !radio::powerDown() && !modem.writes);
  modem.available = true;
  for (unsigned i = 1; i <= 3; ++i) {
    radio::start("test", "pass");
    assert(WiFi.starts == i && !radio::ready());
    WiFi.associated = true;
    assert(!radio::ready());
    WiFi.address = true;
    IPAddress ip(0, 0, 0, 0);
    assert(radio::ready(&ip) && ip.last == 1);
    assert(modem.timeoutMs == MODEM_TIMEOUT && WiFi.timeoutMs == 10000);
    assert(radio::powerDown());
    assert(WiFi.leaves == i && modem.writes == i && modem.queries == i);
    assert(modem.timeoutMs == MODEM_TIMEOUT && !radio::ready());
  }

  // OK alone cannot confirm a stop. Reject nonzero or malformed replies
  // and both transport errors, even if a timeout left a zero in the buffer.
  for (const char* reply : {"1", "2", "3", "", "00", "0junk"}) {
    modem.mode = reply;
    assert(!radio::powerDown() && modem.timeoutMs == MODEM_TIMEOUT);
  }
  modem.mode = "0";
  modem.readOk = false;
  assert(!radio::powerDown() && modem.timeoutMs == MODEM_TIMEOUT);
  modem.readOk = true;
  modem.writeOk = false;
  const unsigned before = modem.queries;
  assert(!radio::powerDown() && modem.queries == before && modem.timeoutMs == MODEM_TIMEOUT);
  std::puts("Radio power tests passed");
}
