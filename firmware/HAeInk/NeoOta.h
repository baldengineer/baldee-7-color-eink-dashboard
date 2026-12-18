#pragma once

// Included only from the Neo sketch, after the MQTT publishing helpers.
#if !defined(HA_EINK_BUILD) || HA_EINK_BUILD <= 0 || HA_EINK_BUILD > 2147483647
#error "Set HA_EINK_BUILD to an increasing positive decimal build number"
#endif
#ifndef HA_EINK_OTA_DRY_RUN
#define HA_EINK_OTA_DRY_RUN 0
#endif
// Only the USB rehearsal can use an existing non-TLS broker. An installer
// always needs MQTT TLS, even if a rehearsal flag is left in the build.
#if !MQTT_TLS && !(HA_EINK_OTA_DRY_RUN == 1 && HA_EINK_OTA_DRY_RUN_PLAIN_MQTT == 1)
#error "Neo OTA requires authenticated MQTT over TLS"
#endif
#ifndef HA_EINK_OTA_TZ
#define HA_EINK_OTA_TZ "CST6CDT,M3.2.0/2,M11.1.0/2"
#endif

#include "NeoOtaStore.h"
#ifdef ARDUINO
#include "NeoOtaTransfer.h"
#include <esp_system.h>
#endif

// Arduino-ESP32's default weak hook validates before setup(). Keep the
// image pending until we can actually check in, even after a watchdog reset.
extern "C" bool verifyRollbackLater() { return true; }

namespace neoOta {
constexpr uint32_t running = HA_EINK_BUILD;
Store store;
Inbox inbox;
Console console;
char requestTopic[56], statusTopic[56];
bool verifying = false;
// Retry lost result acknowledgments across scheduled deep-sleep resets.
// Neither bit can authorize an installation.
#ifdef ARDUINO
RTC_DATA_ATTR
#endif
bool announce = false, deferred = false;
esp_timer_handle_t deadline = nullptr;

inline void rollback() {
  esp_ota_mark_app_invalid_rollback_and_reboot();
  esp_restart();  // pending verification also fails closed on reset
}

inline void begin(bool resumed) {
  pinMode(VBUS_SENSE, INPUT);
#if HA_EINK_OTA_DRY_RUN
  Serial.println("Neo OTA dry run");
#else
#define NEO_TEXT_(n) #n
#define NEO_TEXT(n) NEO_TEXT_(n)
  Serial.println("neo-ota:um_feathers3neo:" NEO_TEXT(HA_EINK_BUILD));
#undef NEO_TEXT
#undef NEO_TEXT_
#endif
  announce = announce || !resumed;
  const bool ok = store.begin();
  if (!ok) Serial.println("OTA disabled: NVS read failed");
  const auto* app = esp_ota_get_running_partition();
  esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
  if (app) esp_ota_get_state_partition(app, &state);
  const Record& job = store.record;
  if (state == ESP_OTA_IMG_PENDING_VERIFY) {
    if (!ok || diagnostics.fault || job.phase != Phase::Testing || job.request.build != running ||
        app->subtype != job.slot) rollback();
    verifying = true;
    dashboardState.restoreAfterUpdate(job.view);
    esp_timer_create_args_t timer{};
    timer.callback = [](void*) { esp_restart(); };
    timer.name = "ota_boot";
    if (esp_timer_create(&timer, &deadline) != ESP_OK ||
        esp_timer_start_once(deadline, 90000000ULL) != ESP_OK) rollback();
  } else if (ok && (job.phase == Phase::Starting || job.phase == Phase::Testing)) {
    // Power loss before selecting the new slot, rollback, or a reset after
    // confirmation but before the final journal write.
    dashboardState.restoreAfterUpdate(job.view);
    const Phase result = job.recovery(running, app ? app->subtype : 0, state == ESP_OTA_IMG_VALID);
    store.save(job, result, result == Phase::Confirmed ? "" : "interrupted");
    announce = true;
  }
}

inline void serialInput() {
  // Bound each pass so a noisy USB connection cannot starve MQTT.
  for (int i = 0; i < 64 && Serial.available(); ++i) {
    switch (console.read(Serial.read())) {
      case Console::Replay: schedule.replay = true; break;
      case Console::Set:
        if (!store.setMinimum(console.mv)) {
          Serial.println("OTA minimum write failed");
          break;
        }
        [[fallthrough]];
      case Console::Query:
        if (store.healthy) Serial.printf("OTA minimum: %u.%03u V\n",
                                         store.minimumMv / 1000, store.minimumMv % 1000);
        else Serial.println("OTA settings unavailable");
        break;
      case Console::Invalid:
        Serial.println("Use ota min, ota min 3.60 (3.50-4.20 V), or ota min default");
        break;
      default: break;
    }
  }
}

inline bool powerOk() {
  const float v = readBatteryVoltage();
  dashboardState.observeBattery(v);
  return store.healthy && enoughPower(digitalRead(VBUS_SENSE) == HIGH, dashboardState.batteryLow(),
                                      v, store.minimumMv);
}

inline bool status(const Request& job, const char* stage, const char* reason) {
  char payload[320];
  JsonDocument doc;
  doc["v"] = 1;
  doc["job"] = job.job;
  doc["running"] = running;
  doc["build"] = job.build;
  doc["stage"] = stage;
  doc["reason"] = reason;
  doc["ts"] = currentTime();
  doc["min_mv"] = store.minimumMv;
  if (doc.overflowed() || measureJson(doc) >= sizeof(payload)) return false;
  if (!publish(statusTopic, payload, serializeJson(doc, payload, sizeof(payload)), true)) return false;
  deferred = !strcmp(stage, "deferred");
  return true;
}

inline bool report() {
  const auto& job = store.record;
  if (!store.healthy) return status({}, "failed", "storage");
  if (job.phase == Phase::Retry && !inbox.request.job[0]) {
    if (!status({}, "idle", "")) return false;
  } else if (!status(job.request, job.stage(), job.reason)) return false;
  announce = false;
  return true;
}

inline bool discovery() {
  // Separate discovery avoids expanding the shared diagnostics packet.
  for (const char* key : {"running", "stage"}) {
    char topic[96], payload[448];
    snprintf(topic, sizeof(topic), "homeassistant/sensor/%s/ota_%s/config", diagnostics.id, key);
    const int n = snprintf(payload, sizeof(payload),
        "{\"name\":\"%s\",\"unique_id\":\"%s_ota_%s\",\"state_topic\":\"%s\","
        "\"value_template\":\"{{ value_json.%s }}\",\"entity_category\":\"diagnostic\","
        "\"device\":{\"identifiers\":[\"%s\"]},\"qos\":1}",
        key[0] == 'r' ? "Firmware build" : "OTA stage", diagnostics.id, key, statusTopic,
        key, diagnostics.id);
    if (n <= 0 || size_t(n) >= sizeof(payload) || !publish(topic, payload, n, true)) return false;
  }
  return true;
}

inline bool subscribe(bool discover) {
  inbox = {};
  snprintf(requestTopic, sizeof(requestTopic), "eink/home/v1/%s/ota/request", diagnostics.id);
  snprintf(statusTopic, sizeof(statusTopic), "eink/home/v1/%s/ota/status", diagnostics.id);
  if (discover && !discovery()) return false;
  inbox.openedMs = sessionMs();
  return mqtt.subscribe(requestTopic, 1);
}

inline void receive(int size) {
  if (mqtt.messageTopic() != requestTopic) return receiveSnapshot(size);
  char payload[384];
  if (size < 0 || size > int(sizeof(payload))) {
    inbox.receive(nullptr, 0, diagnostics.id);
    uint8_t discard[64];
    while (mqtt.available()) {
      if (mqtt.read(discard, sizeof(discard)) <= 0) {
        network.stop();
        break;
      }
    }
    return;
  }
  if (size && mqtt.read((uint8_t*)payload, size) != size) {
    inbox = {};
    network.stop();
    return;
  }
  inbox.receive(payload, size, diagnostics.id);
}

// Called after a successful authenticated subscription and telemetry ACK.
inline bool validateBoot() {
  if (verifying) {
    if (!store.healthy || diagnostics.fault ||
        esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) rollback();
    esp_timer_stop(deadline);
    esp_timer_delete(deadline);
    verifying = false;
    store.save(store.record, Phase::Confirmed, "");
    announce = true;
  }
  return !announce || report();
}

inline const char* blocked() {
  if (!currentTime()) return "clock";
  if (diagnostics.fault) return "panel_fault";
  if (dashboardState.paused()) return "paused";
  if (dashboardState.automaticRestMs(sessionMs())) return "panel_rest";
  if (!powerOk()) return "power";
  return nullptr;
}

enum class Result { Continue, Lost, Disconnected };
inline Result sent(bool ok) { return ok ? Result::Continue : Result::Lost; }

// The installer is synchronous. While it owns the panel and radio, loop()
// cannot process another frame, run a reconnect, or enter deep sleep.
inline const char* install(const Manifest& manifest, bool (*draw)(const char*),
                           bool (*reconnect)()) {
  mqtt.stop();
  delay(power::disconnectMs);
  if (!radio::powerDown()) return "wifi_shutdown";
  const char* hold = blocked();
  if (hold) return hold;
  const time_t utc = currentTime();
  tm local{};
  char label[48];
  if (!utc || setenv("TZ", HA_EINK_OTA_TZ, 1)) return "clock";
  tzset();
  if (!localtime_r(&utc, &local) || !footer(label, local)) return "clock";
  if (!draw(label)) return "display";
#if HA_EINK_OTA_DRY_RUN
  (void)manifest;
  (void)reconnect;
  return "dry_run";
#else
  if (!reconnect()) return "reconnect";
  if (!currentTime() || currentTime() >= store.record.request.expires) return "expired";
  if (!powerOk()) return "power";
  if (!status(store.record.request, "installing", "")) return "mqtt";
  mqtt.stop();
  const auto* target = nextSlot();
  if (!target) return "partition";
  if (const char* error = download(manifest, target, powerOk)) return error;
  if (!powerOk()) return "power";
  Record job = store.record;
  job.slot = target->subtype;
  if (!store.save(job, Phase::Testing, "")) return "storage";
  if (esp_ota_set_boot_partition(target) != ESP_OK) return "boot_slot";
  esp_restart();
  return "restart";
#endif
}

inline Result check(bool (*draw)(const char*), bool (*reconnect)()) {
  if (!validateBoot()) return Result::Lost;
  if (deferred && !inbox.request.job[0] && !inbox.waiting(sessionMs()))
    return sent(status({}, "idle", ""));
  if (!inbox.changed && (power::windowed || sessionMs() - inbox.lastCheck < Diagnostics::intervalMs))
    return Result::Continue;
  inbox.changed = false;
  inbox.lastCheck = sessionMs();
  const Request request = inbox.request;  // stable even during QoS ACKs
  if (!request.job[0]) return Result::Continue;
  if (!store.healthy) return sent(status(request, "failed", "storage"));
  if (store.record.matches(request) && store.record.terminal()) return sent(report());

  Record job;
  job.request = request;
  if (store.record.matches(request)) job.attempts = store.record.attempts;
  const char* error = reject(request, running, currentTime());
  if (!error) {
    if (const char* reason = blocked()) return sent(status(request, "deferred", reason));
  }
  Manifest manifest{};
  bool transient = false;
#if defined(ARDUINO) && !MQTT_TLS
  // The usual MQTT TLS connection sets the ESP clock before HTTPS.
  // For a plain-MQTT rehearsal, set it here only when metadata is due.
  if (!error) {
    const timeval utc{static_cast<time_t>(currentTime()), 0};
    if (!utc.tv_sec || settimeofday(&utc, nullptr) != 0) return sent(status(request, "deferred", "clock"));
  }
#endif
  if (!error) {
    error = preflight(request.build, manifest, transient);
    mqtt.poll();
    if (!mqtt.connected()) return Result::Lost;
    if (inbox.changed) return Result::Continue;  // canceled or replaced
    if (!error) error = reject(request, running, currentTime());
  }
  if (error) {
    const bool retry = transient && ++job.attempts < 3;
    if (!store.save(job, retry ? Phase::Retry : Phase::Failed, error))
      return sent(status(request, "failed", "storage"));
    return sent(report());
  }
  if (const char* reason = blocked()) return sent(status(request, "deferred", reason));
  job.view = dashboardState.view;
  if (!store.save(job, Phase::Starting, "")) return sent(status(request, "failed", "storage"));
  if (!report() || inbox.changed) {
    store.save(job, Phase::Failed, "withdrawn");
    announce = true;
    return Result::Lost;
  }
  error = install(manifest, draw, reconnect);
  // Success restarts the CPU, so reaching here means we kept the old app.
  Serial.printf("OTA stopped: %s\n", error);
  store.save(job, Phase::Failed, error);
  announce = true;
  if (mqtt.connected()) mqtt.stop();
  radio::powerDown();
  inbox = {};
  return Result::Disconnected;
}
}  // namespace neoOta
