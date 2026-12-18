// C++17 board test with simulated pins, Wi-Fi, SDK timers and RTC memory.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>

#define ARDUINO_ESP8266_ADAFRUIT_HUZZAH 1
#define MQTT_TLS 0
#include "../firmware/HAeInk/PowerConfig.h"

constexpr int MOSI = 13, MISO = 12, SCK = 14, SDA = 4, SCL = 5, LED_BUILTIN = 0;
constexpr int HIGH = 1, LOW = 0, OUTPUT = 1, OUTPUT_OPEN_DRAIN = 3;
int levels[17]{}, modes[17]{};
void digitalWrite(int pin, int value) { levels[pin] = value; }
void pinMode(int pin, int mode) { modes[pin] = mode; }
struct { void println(const char*) {} } Serial;
struct {
  void begin(int sda, int scl) { assert(sda == 4 && scl == 5); }
  void setClockStretchLimit(int us) { assert(us == 10000); }
} Wire;

uint32_t now;
uint32_t millis() { return now; }
void delay(uint32_t ms) { now += ms; }
std::function<void()> tick;
struct Ticker {
  void attach_ms(int ms, std::function<void()> callback) {
    assert(ms == 50 && !tick);
    tick = callback;
  }
  void detach() { tick = nullptr; }
};

constexpr int WIFI_OFF = 0, WIFI_STA = 1, WL_CONNECTED = 3;
struct WiFiClient {};
struct IPAddress {
  int last;
  IPAddress(int, int, int, int n) : last(n) {}
  bool operator!=(IPAddress ip) const { return last != ip.last; }
};
struct {
  bool persist = true, retry = true, stuck = false;
  int mode = WIFI_OFF, statusCode = 0, ip = 0;
  void persistent(bool on) { persist = on; }
  void setAutoReconnect(bool on) { retry = on; }
  void begin(const char*, const char*) {
    assert(!persist && !retry);
    mode = WIFI_STA;
  }
  int status() { return statusCode; }
  IPAddress localIP() { return IPAddress(0, 0, 0, ip); }
  int getMode() { return mode; }
  bool forceSleepBegin() {
    if (!stuck) mode = WIFI_OFF;
    return true;
  }
} WiFi;

constexpr int REASON_DEFAULT_RST = 0;
struct {
  uint32_t data[128]{};
  int reason = REASON_DEFAULT_RST;
  bool readable = true, writable = true, corrupt = false;
  auto getResetInfoPtr() { return this; }
  int getFreeHeap() { return 20000; }
  bool rtcUserMemoryRead(uint32_t offset, uint32_t* out, size_t n) {
    assert(offset == 126 && n == 8);
    if (!readable) return false;
    memcpy(out, data + offset, n);
    return true;
  }
  bool rtcUserMemoryWrite(uint32_t offset, uint32_t* in, size_t n) {
    assert(offset == 126 && n == 8);
    if (!writable) return false;
    memcpy(data + offset, in, n);
    if (corrupt) ++data[offset];
    return true;
  }
} ESP;

#include "../firmware/HAeInk/Huzzah8266.h"

void panelHistory() {
  using history::Status;
  uint32_t utc = 123;
  assert(loadHistory(utc) == Status::Empty && !utc);
  assert(!refreshHistory.complete(kEarliestEpoch));
  assert(refreshHistory.startFrame());
  ESP.reason = 6;  // external reset between frame start and hibernation
  assert(loadHistory(utc) == Status::Incomplete && !utc);
  assert(!refreshHistory.complete(kEarliestEpoch));
  assert(refreshHistory.startFrame() && refreshHistory.complete(kEarliestEpoch));
  assert(loadHistory(utc) == Status::Valid && utc == kEarliestEpoch);
  ESP.reason = REASON_DEFAULT_RST;
  assert(loadHistory(utc) == Status::Empty && !utc);
  ESP.reason = 6;
  ESP.data[127] ^= 1;
  assert(loadHistory(utc) == Status::Invalid && !utc);
  ESP.writable = false;
  assert(!refreshHistory.startFrame());
  ESP.writable = true;
  ESP.corrupt = true;
  assert(!refreshHistory.startFrame());
  ESP.corrupt = false;
  assert(refreshHistory.startFrame());
  ESP.writable = false;
  assert(!refreshHistory.complete(kEarliestEpoch));
  assert(loadHistory(utc) == Status::Incomplete && !utc);
  ESP.readable = false;
  assert(loadHistory(utc) == Status::Error && !utc);
}

void led() {
  TapFeedback feedback;
  assert(feedback.begin(false) && modes[0] == OUTPUT_OPEN_DRAIN && levels[0] == HIGH);
  for (auto cue : {TapFeedback::Cue::Ready, TapFeedback::Cue::Wait}) {
    now = UINT32_MAX - 325;
    feedback.blink(cue);
    const int half = cue == TapFeedback::Cue::Ready ? 250 : 100;
    for (int ms = 0; ms < 1000; ms += 50) {
      assert(levels[0] == ((ms / half) % 2) && tick);
      now += 50;
      auto callback = tick;
      callback();
    }
    assert(!tick && levels[0] == HIGH);
  }
}

int main() {
  static_assert(!power::sleepCpu && power::windowed);
  static_assert(kCS == 2 && kDC == 15 && kReset == 16 && kBusy == 12);
  beginBoard();
  for (int pin : {2, 16}) assert(modes[pin] == OUTPUT && levels[pin] == HIGH);
  radio::start("ssid", "pass");
  assert(!radio::ready());
  WiFi.statusCode = WL_CONNECTED;
  assert(!radio::ready());
  WiFi.ip = 3;
  IPAddress ip(0, 0, 0, 0);
  assert(radio::ready(&ip) && ip.last == 3);
  WiFi.stuck = true;
  assert(!radio::powerDown());
  WiFi.stuck = false;
  assert(radio::powerDown() && WiFi.mode == WIFI_OFF);
  radio::start("ssid", "pass");
  assert(WiFi.mode == WIFI_STA);
  led();
  panelHistory();
  std::puts("HUZZAH ESP8266 pins, modem, feedback and RTC history passed.");
}
