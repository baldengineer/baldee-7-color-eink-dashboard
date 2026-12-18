// C++17 host checks for the HUZZAH32 or -DARDUINO_FEATHERS3NEO.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

constexpr int WIFI_OFF = 0, WIFI_STA = 1, WL_CONNECTED = 3, ESP_OK = 0;
struct IPAddress {
  uint8_t last;
  IPAddress(int, int, int, uint8_t n) : last(n) {}
  bool operator!=(IPAddress ip) const { return last != ip.last; }
};
struct {
  bool save = true, reconnect = true, stuck = false;
  int state = WIFI_OFF, statusCode = 0;
  uint8_t last = 0;
  void persistent(bool on) { save = on; }
  void setAutoReconnect(bool on) { reconnect = on; }
  void begin(const char* ssid, const char* password) {
    assert(!save && !reconnect && !strcmp(ssid, "ssid") && !strcmp(password, "pass"));
    state = WIFI_STA;
  }
  int status() const { return statusCode; }
  IPAddress localIP() const { return IPAddress(0, 0, 0, last); }
  bool mode(int next) {
    if (!stuck) state = next;
    return true;
  }
  int getMode() const { return state; }
} WiFi;

uint32_t delayed = 0, sleeps = 0;
uint64_t timerUs = 0;
constexpr int LED_BUILTIN = 13, OUTPUT = 1, HIGH = 1, LOW = 0, INPUT_PULLDOWN = 2;
#if defined(ARDUINO_FEATHERS3NEO)
constexpr int GPIO_NUM_18 = 18, A1 = 18, VBUS_SENSE = 15, INPUT = 0;
bool usbPowered = false, senseConfigured = false;
#else
constexpr int GPIO_NUM_25 = 25, A1 = 25;
#endif
constexpr int GPIO_INTR_HIGH_LEVEL = 5, ESP_SLEEP_WAKEUP_GPIO = 7;
constexpr int ESP_SLEEP_WAKEUP_EXT0 = 2;
uint32_t deepAttempts = 0, released = 0;
bool ext0 = false, canArmExt0 = true;
bool pinHigh = false, gpioWake = false, pinDuringSleep = false, canListen = true;
void pinMode(int pin, int mode) {
#if defined(ARDUINO_FEATHERS3NEO)
  if (pin == VBUS_SENSE) {
    assert(mode == INPUT);
    senseConfigured = true;
    return;
  }
#endif
  assert((pin == 13 && mode == OUTPUT) || (pin == A1 && mode == INPUT_PULLDOWN));
}
int digitalRead(int pin) {
#if defined(ARDUINO_FEATHERS3NEO)
  if (pin == VBUS_SENSE) {
    assert(senseConfigured);
    return usbPowered;
  }
#endif
  assert(pin == A1);
  return pinHigh;
}
int gpio_wakeup_enable(int pin, int mode) {
  assert(pin == A1 && mode == GPIO_INTR_HIGH_LEVEL);
  return ESP_OK;
}
int rtc_gpio_deinit(int pin) { assert(pin == A1); ++released; return ESP_OK; }
int rtc_gpio_pullup_dis(int pin) { assert(pin == A1); return ESP_OK; }
int rtc_gpio_pulldown_en(int pin) { assert(pin == A1); return ESP_OK; }
int esp_sleep_enable_ext0_wakeup(int pin, int level) {
  assert(pin == A1 && level == 1 && !gpioWake && !ext0);
  ext0 = canArmExt0;
  return ext0 ? ESP_OK : -1;
}
int esp_deep_sleep_try_to_start() {
  assert(timerUs && !gpioWake);
  ++deepAttempts;
  if (pinDuringSleep) {
    assert(ext0);
    pinHigh = true;
  }
  return -1;  // actual success never returns
}
int esp_sleep_enable_gpio_wakeup() {
  gpioWake = canListen;
  return canListen ? ESP_OK : -1;
}
void esp_sleep_disable_wakeup_source(int source) {
  if (source == ESP_SLEEP_WAKEUP_EXT0) {
    assert(ext0);
    ext0 = false;
    return;
  }
  assert(source == ESP_SLEEP_WAKEUP_GPIO && gpioWake);
  gpioWake = false;
}
bool canArm = true, canSleep = true;
int esp_sleep_enable_timer_wakeup(uint64_t us) {
  timerUs = us;
  return canArm ? ESP_OK : -1;
}
int esp_light_sleep_start() {
  ++sleeps;
  if (pinDuringSleep) {
    assert(gpioWake);
    pinHigh = true;
  }
  return canSleep ? ESP_OK : -1;
}
void delay(uint32_t ms) { delayed += ms; }
#include "../firmware/HAeInk/HuzzahPower.h"

void checkPower() {
  ProcessorPower cpu;
  cpu.sleepFor(10);  // comparison build
  cpu.begin();
  cpu.sleepFor(1);   // display BUSY
  assert(!sleeps && delayed == 11);
  radio::start("ssid", "pass");
  assert(!radio::ready());
  WiFi.statusCode = WL_CONNECTED;
  assert(!radio::ready());
  WiFi.last = 42;
  IPAddress ip(0, 0, 0, 0);
  assert(radio::ready(&ip) && ip.last == 42);
  WiFi.stuck = true;
  assert(!radio::powerDown());
  cpu.sleepFor(40);
  assert(!sleeps && delayed == 51);
  WiFi.stuck = false;
  assert(radio::powerDown());
  cpu.sleepFor(40);
  assert(sleeps == 1 && timerUs == 40000 && delayed == 51);
  canArm = false;
  cpu.sleepFor(1000);
  assert(sleeps == 1 && delayed == 1051);
  canArm = true;
  canSleep = false;
  cpu.sleepFor(10);
  assert(sleeps == 2 && delayed == 1061);

  assert(tapWake::begin());
  canSleep = true;
  cpu.sleepFor(60000, true);
  assert(timerUs == 60000000 && !gpioWake && sleeps == 3);
  pinDuringSleep = true;
  canSleep = false;  // a high level at entry can reject sleep
  cpu.sleepFor(60000, true);
  assert(!gpioWake && sleeps == 4 && delayed == 1061 && tapWake::asserted());
  cpu.sleepFor(60000, true);  // already latched, no delay
  assert(sleeps == 4 && delayed == 1061);
  pinDuringSleep = pinHigh = false;
  canListen = false;
  cpu.sleepFor(60000, true);
  assert(sleeps == 4 && delayed == 1101);

  canListen = true;
  canArm = false;
  cpu.tryDeepSleep(55000, true);
  canArm = true;
  WiFi.state = WIFI_STA;
  cpu.tryDeepSleep(55000, true);
  WiFi.state = WIFI_OFF;
  canArmExt0 = false;
  cpu.tryDeepSleep(55000, true);
  assert(!deepAttempts && !ext0);
  cpu.tryDeepSleep(30000, false);  // no Movement, timer only
  assert(deepAttempts == 1 && timerUs == 30000000 && !ext0);
  canArmExt0 = true;
  pinDuringSleep = true;
  cpu.tryDeepSleep(55000, true);  // tap races sleep entry
  assert(deepAttempts == 2 && timerUs == 55000000 && !ext0 && released == 2);
  assert(pinHigh);
  cpu.tryDeepSleep(55000, true);  // high before entry
  cpu.sleepFor(55000, true);
  assert(deepAttempts == 2 && sleeps == 4 && delayed == 1101);
  pinHigh = pinDuringSleep = false;
  canSleep = true;
  cpu.sleepFor(20, true);  // GPIO light sleep still available
  assert(sleeps == 5 && !gpioWake);

#if defined(ARDUINO_FEATHERS3NEO)
  // Plugging in the native USB console must inhibit both sleep paths.
  usbPowered = true;
  cpu.sleepFor(20);
  cpu.tryDeepSleep(30000, true);
  assert(sleeps == 5 && delayed == 1121 && deepAttempts == 2 && !ext0);
  usbPowered = false;
  cpu.sleepFor(20);
  cpu.tryDeepSleep(30000, true);
  assert(sleeps == 6 && deepAttempts == 3 && !ext0);
#endif
}

bool lit = false;
uint32_t now = UINT32_MAX - 351;
uint32_t millis() { return now; }
void digitalWrite(int pin, int value) { assert(pin == 13); lit = value == HIGH; }
struct esp_timer_create_args_t {
  void (*callback)(void*);
  void* arg;
  const char* name;
  bool skip_unhandled_events;
} ticks;
using esp_timer_handle_t = esp_timer_create_args_t*;
int esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* handle) {
  ticks = *args;
  *handle = &ticks;
  return ESP_OK;
}
int esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period) {
  assert(timer == &ticks && period == 50000 && ticks.skip_unhandled_events);
  return ESP_OK;
}
#include "../firmware/HAeInk/HuzzahFeedback.h"

void checkFeedback() {
  TapFeedback led;
  assert(led.begin(false) && !lit);
  for (auto cue : {TapFeedback::Cue::Ready, TapFeedback::Cue::Wait}) {
    led.blink(cue);
    assert(led.active());
    const int half = cue == TapFeedback::Cue::Ready ? 250 : 100;
    for (int ms = 0; ms <= 1000; ms += 50, now += 50) {
      ticks.callback(ticks.arg);
      assert(led.active() == (ms < 1000));
      assert(lit == (ms < 1000 && (ms / half) % 2 == 0));
    }
  }
  led.blink(TapFeedback::Cue::Ready);
  ticks.callback(ticks.arg);
  now += 300;
  ticks.callback(ticks.arg);
  assert(!lit);
  led.blink(TapFeedback::Cue::Wait);
  ticks.callback(ticks.arg);
  assert(lit);
  now += 1200;
  ticks.callback(ticks.arg);
  assert(!lit);
}

int main() {
  checkPower();
  checkFeedback();
  puts("ESP32 Wi-Fi, sleep and LED tests passed");
}
