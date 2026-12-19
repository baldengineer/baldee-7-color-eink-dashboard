// Host C++17 with ArduinoJson 7. Use the real application coordinator and
// persistence code, with synchronous callback injection at MQTT boundaries.
#include <cassert>
#include <cstddef>
#include <cstdarg>
#include <cstdlib>
#include <string>
#include <vector>
#ifndef ARDUINO_FEATHERS3NEO
#define ARDUINO_FEATHERS3NEO 1
#endif
#define HA_EINK_OTA 1
#ifndef MQTT_TLS
#define MQTT_TLS 1
#endif
#define HA_EINK_BUILD 7
#define HA_EINK_OTA_TZ "UTC0"
#include "../firmware/HAeInk/PowerSchedule.h"
#include "../firmware/HAeInk/Diagnostics.h"
#include "../firmware/HAeInk/NeoOtaPolicy.h"

#ifdef _WIN32
int setenv(const char* key, const char* value, int) { return _putenv_s(key, value); }
#define tzset _tzset
tm* localtime_r(const time_t* value, tm* out) {
  return localtime_s(out, value) ? nullptr : out;
}
#endif

constexpr int ESP_OK = 0, ESP_ERR_NVS_NOT_FOUND = 1, NVS_READWRITE = 2;
using nvs_handle_t = int;
struct Storage {
  std::string job, pending;
  uint16_t mv = 0, pendingMv = 0;
  bool fail = false;
} storage;
int nvs_open(const char* name, int, int* handle) {
  assert(!strcmp(name, "neo_ota"));
  *handle = 1;
  return ESP_OK;
}
int nvs_get_blob(int, const char* key, void* dest, size_t* n) {
  assert(!strcmp(key, "job_v1"));
  if (storage.job.empty()) return ESP_ERR_NVS_NOT_FOUND;
  assert(*n == storage.job.size());
  memcpy(dest, storage.job.data(), *n);
  return ESP_OK;
}
int nvs_set_blob(int, const char*, const void* value, size_t n) {
  storage.pending.assign(static_cast<const char*>(value), n);
  return ESP_OK;
}
int nvs_get_u16(int, const char* key, uint16_t* value) {
  assert(!strcmp(key, "min_mv"));
  if (!storage.mv) return ESP_ERR_NVS_NOT_FOUND;
  *value = storage.mv;
  return ESP_OK;
}
int nvs_set_u16(int, const char*, uint16_t mv) { storage.pendingMv = mv; return ESP_OK; }
int nvs_commit(int) {
  if (storage.fail) return -1;
  if (!storage.pending.empty()) storage.job = storage.pending;
  if (storage.pendingMv) storage.mv = storage.pendingMv;
  return ESP_OK;
}
void nvs_close(int) { storage.pending.clear(); storage.pendingMv = 0; }

struct esp_partition_t { uint8_t subtype; } activeApp{16}, newApp{17};
enum esp_ota_img_states_t { ESP_OTA_IMG_UNDEFINED, ESP_OTA_IMG_PENDING_VERIFY, ESP_OTA_IMG_VALID };
esp_ota_img_states_t imageState;
struct esp_timer_create_args_t { void (*callback)(void*); const char* name; };
using esp_timer_handle_t = void (*) (void*);
esp_timer_handle_t watchdog;
int esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* out) {
  *out = args->callback;
  return ESP_OK;
}
int esp_timer_start_once(esp_timer_handle_t f, uint64_t us) {
  assert(us == 90000000);
  watchdog = f;
  return ESP_OK;
}
void esp_timer_stop(esp_timer_handle_t f) { assert(f == watchdog); watchdog = nullptr; }
void esp_timer_delete(esp_timer_handle_t) {}
const esp_partition_t* esp_ota_get_running_partition() { return &activeApp; }
int esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* out) {
  *out = imageState;
  return ESP_OK;
}
enum Reset { Reboot, Rollback };
void esp_restart() { throw Reboot; }
void esp_ota_mark_app_invalid_rollback_and_reboot() { throw Rollback; }
int esp_ota_mark_app_valid_cancel_rollback() {
  assert(imageState == ESP_OTA_IMG_PENDING_VERIFY && watchdog);
  imageState = ESP_OTA_IMG_VALID;
  return ESP_OK;
}

constexpr int VBUS_SENSE = 15, HIGH = 1, INPUT = 0;
bool usb;
float volts;
void pinMode(int pin, int mode) { assert(pin == VBUS_SENSE && mode == INPUT); }
int digitalRead(int pin) { assert(pin == VBUS_SENSE); return usb ? HIGH : 0; }
float readBatteryVoltage() { return volts; }
struct {
  std::string input, log;
  bool available() { return !input.empty(); }
  char read() { char c = input[0]; input.erase(0, 1); return c; }
  void println(const char* s) { log += s; }
  void printf(const char* format, ...) {
    char out[120];
    va_list args;
    va_start(args, format);
    vsnprintf(out, sizeof(out), format, args);
    va_end(args);
    log += out;
  }
} Serial;
Diagnostics diagnostics;
DashboardState dashboardState;
power::Schedule schedule;
uint32_t nowMs, epoch;
uint32_t sessionMs() { return nowMs; }
uint32_t currentTime() { return epoch; }
void delay(uint32_t ms) { nowMs += ms; }
namespace radio {
bool online = true;
bool powerDown() { online = false; return true; }
}

const char* offer = R"({"v":1,"device":"eink-010203040506","job":"test-8","board":"um_feathers3neo","build":8,"expires":1900000000})";
namespace neoOta { void receive(int); }
struct {
  std::string topic, data, onSubscribe;
  bool live = true, cancelOnPoll = false;
  bool connected() { return live; }
  void stop() { live = false; }
  void message(const std::string& payload) {
    data = payload;
    neoOta::receive(int(data.size()));
    assert(data.empty());
  }
  bool subscribe(const char* name, int qos) {
    assert(qos == 1 && !strcmp(name, "eink/home/v1/eink-010203040506/ota/request"));
    topic = name;
    if (!onSubscribe.empty()) message(onSubscribe);
    return true;
  }
  void poll() { if (cancelOnPoll) message(""); }
  const std::string& messageTopic() { return topic; }
  bool available() { return !data.empty(); }
  int read(uint8_t* out, int n) {
    if (size_t(n) > data.size()) n = int(data.size());
    memcpy(out, data.data(), n);
    data.erase(0, n);
    return n;
  }
} mqtt;
struct { void stop() { mqtt.stop(); } } network;
int snapshots;
void receiveSnapshot(int) { mqtt.data.clear(); ++snapshots; }
struct Report { std::string stage, reason; uint16_t minimum; };
std::vector<Report> reports;
bool cancelOnAck, lostAck;
int discoveries;
bool publish(const char* topic, const char* payload, size_t n, bool retained) {
  assert(radio::online && mqtt.connected() && retained);
  JsonDocument msg;
  assert(!deserializeJson(msg, payload, n));
  if (std::string(topic).find("homeassistant/sensor/") == 0) {
    assert(msg["state_topic"] == "eink/home/v1/eink-010203040506/ota/status");
    ++discoveries;
    return true;
  }
  assert(!strcmp(topic, "eink/home/v1/eink-010203040506/ota/status"));
  assert(msg["running"] == 7 && msg["ts"] == epoch);
  reports.push_back({msg["stage"].as<const char*>(), msg["reason"].as<const char*>(),
                     msg["min_mv"].as<uint16_t>()});
  if (cancelOnAck && reports.back().stage == "starting") mqtt.message("");
  return !lostAck;
}

int preflights, draws, downloads, switches;
bool displayOK, dropPower;
const char* metadataError;
const char* imageError;
namespace neoOta {
struct Manifest { uint32_t build; };
const esp_partition_t* nextSlot() { return &newApp; }
const char* preflight(uint32_t build, Manifest& m, bool& transient) {
  assert(build == 8 && radio::online && mqtt.connected());
  ++preflights;
  m.build = build;
  transient = metadataError != nullptr;
  return metadataError;
}
const char* download(const Manifest& m, const esp_partition_t* slot, bool (*powerOk)()) {
  assert(m.build == 8 && slot == &newApp && powerOk());
  assert(draws == 1 && displayOK && radio::online && reports.back().stage == "installing");
  ++downloads;
  return imageError;
}
}
int esp_ota_set_boot_partition(const esp_partition_t* slot) {
  assert(slot == &newApp && downloads == 1 && !imageError);
  ++switches;
  return ESP_OK;
}

#include "../firmware/HAeInk/NeoOta.h"
using namespace neoOta;

bool draw(const char* line) {
  assert(!radio::online && !mqtt.connected() && reports.back().stage == "starting");
  assert(!strcmp(line, " (3:07 PM): Update In Progress"));
  ++draws;
  if (displayOK) {
    dashboardState.displayed(nowMs);
    dashboardState.restoreAfterUpdate();
  }
  return displayOK;
}
bool reconnect() {
  assert(draws && displayOK && !radio::online);
  if (dropPower) volts = 3.59f;
  mqtt.live = radio::online = true;
  return true;
}
Result run() { return check(draw, reconnect); }
void connectBroker(const std::string& request = "") {
  mqtt = {};
  mqtt.onSubscribe = request;
  radio::online = true;
  assert(subscribe(true));
}
void powerCycle(esp_ota_img_states_t state = ESP_OTA_IMG_VALID) {
  store = {};
  inbox = {};
  watchdog = deadline = nullptr;
  verifying = false;
  imageState = state;
  dashboardState = {};
  begin(false);
}
void fresh() {
  storage = {};
  diagnostics = {};
  const uint8_t mac[] = {1, 2, 3, 4, 5, 6};
  diagnostics.identify(mac);
  reports.clear();
  discoveries = snapshots = preflights = draws = downloads = switches = 0;
  nowMs = kGuardMs;
  epoch = 1800025620;  // 2027-01-15 15:07 UTC
  volts = 3.6f;
  metadataError = imageError = nullptr;
  usb = dropPower = cancelOnAck = lostAck = false;
  displayOK = true;
  powerCycle();
  connectBroker(offer);
}
template<class F> void expectReset(Reset expected, F fn) {
  try { fn(); assert(false); } catch (Reset actual) { assert(actual == expected); }
}
void legacyJob(uint32_t view) {
  // Preserve the original job_v1 offsets when booting from an older installer.
  static_assert(sizeof(Record) == 108 && offsetof(Record, legacyView) == 56);
  Record job{};
  job.request = inbox.request;
  job.request.build = running;
  job.slot = activeApp.subtype;
  job.phase = Phase::Testing;
  job.legacyView = view;
  storage.job.assign(reinterpret_cast<const char*>(&job), sizeof(job));
}
void trial() {
  legacyJob(1);  // Old installer was displaying the alternate screen.
  powerCycle(ESP_OTA_IMG_PENDING_VERIFY);
  connectBroker();
  assert(verifyRollbackLater() && verifying && watchdog && !dashboardState.manualPending());
}

int main() {
  fresh();
  assert(discoveries == 2 && inbox.changed);
  mqtt.message(std::string(512, 'x'));
  assert(!inbox.request.valid);
  mqtt.topic = "eink/home/v1/snapshot";
  mqtt.message("{}");
  assert(snapshots == 1);
  connectBroker(offer);
  connectBroker();  // canceled while asleep, no retained replay
  assert(run() == Result::Continue && !preflights && reports.back().stage == "idle");
  mqtt.message(offer);
  mqtt.cancelOnPoll = true;
  assert(run() == Result::Continue && preflights == 1 && !draws && !downloads);

  fresh();
  cancelOnAck = true;
  assert(run() == Result::Lost && !draws && !downloads);
  fresh();
  --nowMs;
  dashboardState.requestRefresh(nowMs);
  assert(run() == Result::Continue && reports.back().reason == "panel_rest" && !preflights);
  fresh();
  Snapshot hold{};
  hold.ts = epoch;
  hold.paused = true;
  dashboardState.accept(hold, epoch, nowMs);
  assert(run() == Result::Continue && reports.back().reason == "paused" && !preflights && !draws);

  // The installer must take its own reading even after a good MQTT report.
  // 3.599 V would display as 3.60 V. Only the actual low should set the latch.
  for (float sample : {2.9197f, NAN, 3.599f}) {
    fresh();
    dashboardState.observeBattery(4.06f);
    volts = sample;
    assert(run() == Result::Continue && reports.back().reason == "power");
    assert(!preflights && !draws && !downloads && !switches);
    assert(dashboardState.batteryLow() == (sample <= 3.4f));
    assert(isnan(sample) ? isnan(dashboardState.batteryVoltage)
                         : dashboardState.batteryVoltage == sample);
  }

  fresh();
  Serial.input = "ota min 3.70\r\n";
  serialInput();
  powerCycle();
  connectBroker(offer);
  assert(run() == Result::Continue && !preflights && reports.back().reason == "power");
  assert(reports.back().minimum == 3700);
  usb = true;
  displayOK = false;
  connectBroker(offer);
  assert(run() == Result::Disconnected && draws == 1 && !downloads);
  assert(store.record.phase == Phase::Failed && !strcmp(store.record.reason, "display"));
  fresh();
  dropPower = true;
  assert(run() == Result::Disconnected && draws == 1 && !downloads && !switches);
  fresh();
  storage.fail = true;
  assert(run() == Result::Continue && !draws && reports.back().reason == "storage");

  fresh();
  metadataError = "https_connect";
  for (int i = 1; i <= 4; ++i) {
    powerCycle();
    connectBroker(offer);
    assert(run() == Result::Continue);
    assert(reports.back().stage == (i < 3 ? "deferred" : "failed"));
  }
  assert(preflights == 3 && !draws && !downloads);

  fresh();
  imageError = "bad_digest";
#if HA_EINK_OTA_DRY_RUN
  assert(run() == Result::Disconnected && draws == 1 && !downloads && !switches);
  assert(!strcmp(store.record.reason, "dry_run"));
#else
  assert(run() == Result::Disconnected && downloads == 1 && !switches);
  assert(!dashboardState.due(nowMs + kGuardMs - 1) && dashboardState.due(nowMs + kGuardMs));
  powerCycle();
  connectBroker(offer);
  assert(run() == Result::Continue && reports.back().reason == "bad_digest" && downloads == 1);

  fresh();
  expectReset(Reboot, run);
  assert(switches == 1 && store.record.phase == Phase::Testing && store.record.slot == 17);
  assert(store.record.legacyView == 0);
  powerCycle();  // old slot running again
  connectBroker(offer);
  assert(run() == Result::Continue && reports.back().stage == "rolled_back");
  assert(!dashboardState.manualPending() && downloads == 1);
  fresh();
  trial();
  lostAck = true;
  assert(run() == Result::Lost && !watchdog && !verifying && imageState == ESP_OTA_IMG_VALID);
  lostAck = false;
  powerCycle();
  connectBroker();
  assert(run() == Result::Continue && reports.back().stage == "confirmed");
  assert(store.record.legacyView == 0);
  fresh();
  legacyJob(2);  // Invalid in every job_v1 record.
  expectReset(Rollback, [] { powerCycle(ESP_OTA_IMG_PENDING_VERIFY); });
  fresh();
  trial();
  expectReset(Reboot, [] { watchdog(nullptr); });
  fresh();
  expectReset(Rollback, [] { powerCycle(ESP_OTA_IMG_PENDING_VERIFY); });
#endif
}
