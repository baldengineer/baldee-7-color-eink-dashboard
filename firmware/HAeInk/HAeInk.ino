// Home Assistant dashboard. Stage arduino_secrets.h outside the repository.
#if defined(ARDUINO_FEATHERS3NEO)
#ifndef HA_EINK_NEO_SKETCH
#error "Open FeatherS3Neo/FeatherS3Neo.ino for the UM FeatherS3 Neo"
#endif
#else
#include "arduino_secrets.h"
#endif
#include <Wire.h>
#include "PowerSchedule.h"
#if HA_EINK_ESP32
#if defined(ARDUINO_FEATHER_ESP32)
#include "Huzzah32.h"
#endif
#include "Esp32Board.h"
#include "HuzzahBattery.h"
SET_LOOP_TASK_STACK_SIZE(16384);  // discovery buffer plus TLS call stack
#elif defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
#include <memory>
#include "Huzzah8266.h"
#elif defined(ARDUINO_UNOWIFIR4)
#include "UnoR4.h"
#else
#error "Select UNO R4 WiFi, Adafruit ESP32 Feather or Adafruit Feather HUZZAH ESP8266 (core 3.1.2)"
#endif
#include <WiFiUdp.h>
#include <ArduinoMqttClient.h>
#include "DashboardSession.h"
#include "Decode.h"
#include "Thermo.h"
#include "Movement.h"
#include "Panel.h"
#if HA_EINK_ESP32
#include "HuzzahSleep.h"
RTC_DATA_ATTR deepSleep::Checkpoint checkpoint;
bool allowDeepSleep = deepSleep::enabled;
bool tapPinReady = false;
#endif

MqttClient mqtt(network);
constexpr char kTopic[] = "eink/home/v1/snapshot";
ProcessorPower processor;
DashboardSession session;
auto& schedule = session.schedule;
auto& dashboardState = session.dashboard;
auto& diagnostics = session.diagnostics;
auto& climate = session.climate;
Thermo thermo;
Movement movement;
TapFeedback feedback;
bool waitingForClock = false;

// The ESP timer restarts at zero on deep wake. Only the session clock
// spans boots. Peripheral timeouts and LED pulses still use local millis().
uint32_t bootOffset = 0;
uint32_t sessionMs() { return bootOffset + millis(); }

void reportMemory() {
  Serial.print(kMemoryLabel);
  Serial.println(freeMemory());
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
#ifdef UMM_INFO
  Serial.print(F("Largest free block bytes="));
  Serial.println(ESP.getMaxFreeBlockSize());
#endif
  Serial.print(F("Minimum free stack bytes="));
  Serial.println(ESP.getFreeContStack());
#endif
}

// WiFi.getTime() can block for ten seconds on older USB bridge firmware.
// Use a bounded UDP query to the same NTP endpoint as WiFiS3's example.
// Only a time request is sent. Neither HA data nor credentials go to NTP.
uint32_t queryTime() {
  const IPAddress server(162, 159, 200, 123);
  WiFiUDP udp;
  if (!udp.begin(2390)) return 0;
  uint8_t packet[48] = {};
  packet[0] = 0x23;  // NTP version 4, client mode
  // The server echoes our transmit timestamp in its origin field.
  const uint32_t tag = micros();
  memcpy(packet + 44, &tag, sizeof(tag));
  uint32_t epoch = 0;
  if (udp.beginPacket(server, 123) && udp.write(packet, sizeof(packet)) == sizeof(packet)
      && udp.endPacket()) {
    const uint32_t start = millis();
    while (millis() - start < 2500) {
      processor.sleepFor(40);
#if HA_EINK_ESP32
      // NetworkUDP won't parse the next datagram while a rejected packet
      // or an NTP extension is still buffered. WiFiS3 clears it on parse.
      udp.clear();
#endif
      if (udp.parsePacket() < 48 || udp.remotePort() != 123 ||
          !(udp.remoteIP() == server)) continue;
      if (udp.read(packet, sizeof(packet)) != sizeof(packet)) continue;
      if ((packet[0] & 7) != 4 || (packet[0] >> 6) == 3 ||
          packet[1] == 0 || packet[1] > 15 ||
          memcmp(packet + 28, &tag, sizeof(tag)) != 0) continue;
      for (int i = 40; i < 44; ++i) epoch = (epoch << 8) | packet[i];
      // An unset transmit time would wrap into 2036 and grant false credit.
      if (!epoch && !(packet[44] | packet[45] | packet[46] | packet[47])) continue;
      epoch -= 2208988800UL;  // NTP 1900 epoch to Unix 1970 epoch
      break;
    }
  }
  udp.stop();
  return epoch >= kEarliestEpoch ? epoch : 0;
}

uint32_t utcAt(uint32_t now) {
  const uint32_t elapsed = now - session.syncedAt;
  if (elapsed >= kDayMs) session.epoch = 0;
  return session.epoch ? session.epoch + elapsed / 1000 : 0;
}

uint32_t currentTime() { return utcAt(sessionMs()); }

void syncClock(uint32_t maxAgeMs) {
  if (currentTime() && sessionMs() - session.syncedAt < maxAgeMs) return;
  if (session.triedAt && sessionMs() - session.triedAt < power::clockRetryMs) return;
  session.triedAt = sessionMs();
  const uint32_t result = queryTime();
  if (result) {
    session.epoch = result;
    session.syncedAt = sessionMs();
    session.queryMs = session.syncedAt - session.triedAt;
    Serial.println("Clock synchronized via NTP");
    if (session.savedSleep) {
      if (result < session.savedSleep || session.queryMs > 5000) {
        Serial.println(F("Future sleep bound or slow sync. Keeping boot waits."));
      } else {
        const uint32_t age = history::safeAge(session.savedSleep, result);
        dashboardState.recover(session.syncedAt, age);
        Serial.print("Recovered panel rest s>=");
        Serial.println(age);
      }
      session.savedSleep = 0;
    }
  } else {
    Serial.println(F("Clock sync failed. Will retry while online."));
  }
}

// In ArduinoMqttClient the metadata is available only before the last
// byte is read. Consume even a rejected message to finish the QoS 1 ACK.
void receiveSnapshot(int size) {
  const bool rightTopic = mqtt.messageTopic() == kTopic;
  Serial.print("MQTT retained=");
  Serial.print(mqtt.messageRetain());
  Serial.print(" qos=");
  Serial.print(mqtt.messageQoS());
  Serial.print(" bytes=");
  Serial.println(size);

  static uint8_t payload[kMaxPayload];
  if (!rightTopic || size <= 0 || size > int(sizeof(payload))) {
    Serial.println(F("REJECT unexpected topic or payload size"));
    uint8_t discard[64];
    while (mqtt.available()) {
      if (mqtt.read(discard, sizeof(discard)) <= 0) {
        network.stop();
        break;
      }
    }
    return;
  }
  if (mqtt.read(payload, size) != size) {
    Serial.println("REJECT incomplete message");
    network.stop();
    return;
  }

  // poll() can dispatch several messages. Check each, holding only the
  // newest valid snapshot. No display or network clock I/O in this callback.
  Snapshot next{};
  if (!decodeSnapshot(payload, size, next)) {
    Serial.println(F("REJECT malformed JSON or invalid v1 fields"));
    return;
  }
  const uint32_t now = currentTime();
  const bool wasPaused = dashboardState.paused();
  const Verdict result = dashboardState.accept(next, now, sessionMs());
  // Change the MQTT expiry to match the new check-in period. Keep the
  // discovery buffer and TLS/JSON allocations out of the receive callback.
  if (dashboardState.paused() != wasPaused) session.discoveryPending = true;
  if (result != Verdict::Future && result != Verdict::Older) schedule.received = true;
  Serial.print("Snapshot ts=");
  Serial.print(next.ts);
  if (now) {
    Serial.print(" age_s=");
    Serial.print(now > next.ts ? now - next.ts : 0);
  }
  switch (result) {
    case Verdict::Unverified:
      waitingForClock = true;
      Serial.println(F(" UNVERIFIED, will request retained replay"));
      return;
    case Verdict::Future: Serial.println(" REJECT future timestamp"); return;
    case Verdict::Older: Serial.println(" REJECT out of order"); return;
    case Verdict::Duplicate: Serial.println(" DUPLICATE"); return;
    case Verdict::Stale: Serial.println(" STALE"); return;
    case Verdict::Fresh: Serial.println(dashboardState.paused() ? " PAUSED" : " FRESH"); break;
  }
  // Compare to the publisher's trace without logging household readings.
  uint32_t hash = 2166136261UL;
  for (int i = 0; i < size; ++i) hash = (hash ^ payload[i]) * 16777619UL;
  Serial.print("Payload FNV-1a=");
  Serial.println(hash, HEX);
  reportMemory();
}

bool subscribeSnapshot() {
  if (!mqtt.subscribe(kTopic, 1)) {
    Serial.println("MQTT subscription failed");
    network.stop();
    return false;
  }
  Serial.print("Subscribed ");
  Serial.print(kTopic);
  Serial.print(" qos=");
  Serial.println(mqtt.subscribeQoS());
  return true;
}

// Supplying the length streams past ArduinoMqttClient's 256-byte buffer.
// Keep each WiFiS3 modem write small. A short write invalidates the packet.
bool publish(const char* topic, const char* payload, size_t size, bool retain) {
  if (!size || !mqtt.beginMessage(topic, (unsigned long)size, retain, 1, false))
    return false;
  while (size) {
    const size_t chunk = size > 512 ? 512 : size;
    if (mqtt.write((const uint8_t*)payload, chunk) != chunk) return false;
    payload += chunk;
    size -= chunk;
  }
  return mqtt.endMessage() == 1;
}

#if HA_EINK_OTA
#include "NeoOta.h"
#endif

bool openMqtt() {
  if (mqtt.connect(MQTT_HOST, MQTT_PORT)) return true;
  Serial.print(F("MQTT connect error="));
  Serial.println(mqtt.connectError());
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
#if MQTT_TLS
  const int error = network.getLastSSLError();
  if (error) {
    Serial.print(F("BearSSL error="));
    Serial.println(error);
  }
#endif
  reportMemory();
#endif
  return false;
}

bool connectAndDiscover() {
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  // Keep the config off the 4 KiB stack. Release the JsonDocument before
  // BearSSL allocates its record buffers, then free the text before subscribing.
  struct Message { char text[Diagnostics::configSize]; };
  std::unique_ptr<Message> message(new (std::nothrow) Message);
  if (!message) return false;
  auto& config = message->text;
#else
  char config[Diagnostics::configSize];
#endif
  const size_t size = diagnostics.discovery(config, dashboardState.paused());
  return size && openMqtt() && publish(diagnostics.configTopic, config, size, true);
}

bool stationReady() {
  IPAddress ip(0, 0, 0, 0);
  if (!radio::ready(&ip)) return false;
  for (int i = 0; i < 4; ++i) dashboardState.station.ip[i] = ip[i];
  return true;
}

bool connectBroker() {
  Serial.println("Wi-Fi connected");
  // Cache both addresses before even a time sync or TLS failure can end
  // the window. On a failed WiFiS3 query keep the last known MAC for
  // display, but never register an all-zero device in Home Assistant.
  byte mac[6] = {};
  WiFi.macAddress(mac);
  if (!dashboardState.station.updateMAC(mac)) {
    Serial.println("Wi-Fi MAC unavailable");
    return false;
  }
  // Re-anchor to UTC in scheduled windows without waking just for NTP.
  syncClock(kGuardMs);
#if HA_EINK_ESP32 && MQTT_TLS
  // mbedTLS checks the broker certificate against the ESP32 system clock.
  const timeval utc{static_cast<time_t>(currentTime()), 0};
  if (!utc.tv_sec || settimeofday(&utc, nullptr) != 0) {
    Serial.println("Waiting for NTP before MQTT TLS");
    return false;
  }
#elif defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH) && MQTT_TLS
  const uint32_t utc = currentTime();
  if (!utc) {
    Serial.println(F("Waiting for NTP before MQTT TLS"));
    return false;
  }
  network.setX509Time(utc);
#endif
  diagnostics.identify(mac);
  mqtt.setId(diagnostics.id);
  mqtt.beginWill(diagnostics.availabilityTopic, 7, true, 1);
  mqtt.print("offline");
  mqtt.endWill();
  // Retained discovery survives intentional disconnects. Send it before
  // subscribing, so the decoder never shares the larger config buffer.
  const bool discover = session.discoveryPending || sessionMs() - session.discoveredAt >= kDayMs;
  if (discover) {
    if (!connectAndDiscover()) {
      Serial.println(F("MQTT discovery failed"));
      return false;
    }
    session.discoveryPending = false;
    session.discoveredAt = sessionMs();
  } else if (!openMqtt()) return false;
  waitingForClock = false;
#if HA_EINK_OTA
  if (!neoOta::subscribe(discover)) return false;
#endif
  if (!subscribeSnapshot() ||
      !publish(diagnostics.availabilityTopic, "online", 6, true)) {
    Serial.println(F("MQTT subscription or availability failed"));
    return false;
  }
  diagnostics.pending = true;
  Serial.println(F("MQTT connected. Send r to request retained replay."));
  return true;
}

void storageFault() {
  diagnostics.fault = true;
  diagnostics.pending = true;
  Serial.println(F("FAULT display stopped. Unable to verify refresh history."));
}

void setup() {
  Serial.begin(115200);
  if (power::sleepCpu) processor.begin();
  bool resumed = false;
#if HA_EINK_ESP32
  const auto resetReason = esp_reset_reason();
  const auto cause = esp_sleep_get_wakeup_cause();
  const bool deepWake = resetReason == ESP_RST_DEEPSLEEP &&
                        (cause == ESP_SLEEP_WAKEUP_TIMER || cause == ESP_SLEEP_WAKEUP_EXT0);
  if (!deepWake) processor.sleepFor(2000);
#else
  processor.sleepFor(2000);
#endif
  beginBoard();
#if HA_EINK_ESP32 && HA_EINK_USE_INT1
  tapPinReady = tapWake::begin();
  if (tapPinReady) {
    movement.useInterrupt(tapWake::asserted);
    Serial.print("Movement INT1 enabled on A1 (GPIO ");
    Serial.print(int(tapWake::pin));
    Serial.println(")");
  } else {
    Serial.println("Movement INT1 unavailable. Falling back to polling.");
  }
#endif
#if HA_EINK_ESP32
  movement.track(diagnostics.movement);
  if (deepWake) {
    // Let I2C settle once after Wire.begin(), whichever sensor reads first.
    delay(5);
    const bool timer = cause == ESP_SLEEP_WAKEUP_TIMER;
    resumed = checkpoint.restore(session, movement, bootOffset, millis(), rtcMillis(), timer);
    if (resumed) Serial.println(timer ? "Deep wake: timer" : "Deep wake: INT1");
    else {
      allowDeepSleep = false;
      Serial.println("Invalid sleep state. Using cold recovery and light sleep.");
    }
  }
#endif
  Serial.print("Check-in seconds=");
  Serial.println(dashboardState.paused() ? power::pausedSeconds : power::updateSeconds);
  Serial.println(power::windowed ? "Windowed Wi-Fi" : "Continuous Wi-Fi");
  display.epd2.setBusyCallback([](const void*) { processor.sleepFor(1); });
  if (!feedback.begin(power::continuousScan)) Serial.println("Tap feedback unavailable");
  // Reopen the NVS history for future frame markers, but never apply boot
  // credit again on a valid resume. Preserve a pending cold-start NTP check.
  uint32_t bound = 0;
  const auto status = loadHistory(bound);
  if (resumed && status == history::Status::Error) storageFault();
  if (!resumed) {
    session.savedSleep = bound;
#if HA_EINK_ESP32
    // A normal timer or tap wake restores the previous reason with the session.
    snprintf(diagnostics.resetReason, sizeof(diagnostics.resetReason), "%s", resetReasonName(resetReason));
    Serial.print("Reset reason: ");
    Serial.println(diagnostics.resetReason);
    if (refreshHistory.batteryFrame()) dashboardState.restoreBatteryFrame();
#endif
    switch (status) {
      case history::Status::Valid: Serial.println(F("Saved panel time. Awaiting NTP.")); break;
      case history::Status::Empty: Serial.println(F("No panel history. Using boot waits.")); break;
      case history::Status::Invalid: Serial.println(F("Invalid panel history. Using boot waits.")); break;
      case history::Status::Incomplete: Serial.println(F("Undated or interrupted frame. Using boot waits.")); break;
      case history::Status::Error: storageFault(); break;
    }
  }
  mqtt.setCleanSession(true);
  mqtt.setUsernamePassword(MQTT_USER, MQTT_PASS);
  mqtt.setKeepAliveInterval(120000UL);
  mqtt.setConnectionTimeout(10000UL);
#if HA_EINK_OTA
  neoOta::begin(resumed);
  mqtt.onMessage(neoOta::receive);
#else
  mqtt.onMessage(receiveSnapshot);
#endif
}

void serviceSensors(bool drawing) {
  const uint32_t age = sessionMs() - session.lastThermo;
  if (session.thermoSampled && age < (drawing ? 1000UL : power::thermoMs)) return;
#if HA_EINK_ESP32
  // Check VBAT on the existing one-minute sensor wake, even if MQTT is
  // offline or the panel has no work. Also check before an ordinary draw.
  if (!drawing || !dashboardState.batteryLow())
    dashboardState.observeBattery(readBatteryVoltage());
#endif
  float celsius = NAN, humidity = NAN;
  const bool ok = thermo.read(celsius, humidity);
  if (!session.thermoSampled || ok != isfinite(climate.celsius)) {
    Serial.println(ok ? "Modulino Thermo ready" : "Modulino Thermo unavailable");
    if (thermo.address()) {
      Serial.print("Thermo I2C address 0x");
      Serial.println(thermo.address(), HEX);
    }
    diagnostics.pending = true;
  }
  session.thermoSampled = true;
  session.lastThermo = sessionMs();
  climate.record(session.lastThermo, celsius, humidity);
}

void serviceMovement() {
  const Gesture gesture = movement.poll(sessionMs());
  if (gesture == Gesture::None || dashboardState.batteryLow() || dashboardState.paused()) return;
  if (diagnostics.fault) {
    feedback.blink(TapFeedback::Cue::Wait);
    return;
  }
  const uint32_t now = sessionMs();
  const bool deferred = gesture == Gesture::Double ? dashboardState.toggleView(now)
                                                  : dashboardState.requestRefresh(now);
  feedback.blink(deferred ? TapFeedback::Cue::Wait : TapFeedback::Cue::Ready);
  if (gesture == Gesture::Triple) Serial.println("Triple tap: refresh requested");
  else Serial.println(dashboardState.view == View::Entries ?
                      "Double tap: alternate selected" : "Double tap: dashboard selected");
}

bool renderPanel(const char* updateFooter);

void servicePanel(bool canStart) {
  const uint32_t now = sessionMs();
  const Screen previous = dashboardState.mode;
  dashboardState.tick(now);
  if (previous != dashboardState.mode) Serial.println("STALE no fresh sample for 35 min");

  static uint32_t lastWait = 0;
  static bool lastManual = false;
  const bool manual = dashboardState.manualPending();
  const uint32_t wait = dashboardState.remainingMs(now);
  if (!diagnostics.fault && wait && (manual != lastManual || wait > lastWait ||
                                     lastWait - wait >= 30000)) {
    Serial.print(manual ? "Tap queued, remaining s=" : "Automatic refresh remaining s=");
    Serial.println((wait + 999) / 1000);
    lastWait = wait;
    lastManual = manual;
  }
  if (!wait) lastWait = 0;
  const bool drawing = canStart && !diagnostics.fault && dashboardState.due(now);
  // Bound oscillator drift in the saved UTC estimate without polling NTP
  // continuously. A failed sync never holds the frame for a retry.
  if (drawing && !power::windowed && schedule.phase == power::Phase::Receiving)
    syncClock(kGuardMs);
  if (!drawing) return;
  serviceSensors(true);
  // A low reading can cancel a recovery or replace a short manual guard
  // with the automatic guard. Recheck before writing a frame marker.
  if (!dashboardState.due(sessionMs())) return;
  renderPanel(nullptr);
}

bool renderPanel(const char* updateFooter) {
  const uint32_t now = sessionMs();
  // All pages use the same local readings and Home Assistant sample.
  dashboardState.tick(sessionMs());
  const Screen mode = dashboardState.mode;
  const bool batteryLow = dashboardState.batteryLow();
  if (updateFooter && (batteryLow || diagnostics.fault || dashboardState.automaticRestMs(now))) return false;
  if (updateFooter) Serial.println(updateFooter);
  else if (batteryLow) Serial.println("View empty battery");
  else if (dashboardState.outage() == Outage::NoWiFi) Serial.println("No WiFi");
  else if (dashboardState.outage() == Outage::NoHomeAssistant) Serial.println("No Home Assistant");
  else if (dashboardState.view == View::Entries && !updateFooter)
    Serial.println(dashboardState.sample.ui.enabled ? "View forecast" : "View entries");
  else Serial.println(dashboardState.sample.ui.enabled ? "View adaptive dashboard" : "View dashboard");
  Serial.print("Frame ");
  Serial.print(mode == Screen::Fresh ? "FRESH" : mode == Screen::Stale ? "STALE" : "WAITING");
  Serial.print(" ts=");
  Serial.println(dashboardState.sample.ts);
  session.savedSleep = 0;
  if (!refreshHistory.startFrame()) {
    storageFault();
    return false;
  }
  if (!showFrame(dashboardState, climate, updateFooter)) {
    diagnostics.fault = true;
    diagnostics.pending = true;
    Serial.println(F("FAULT display stopped. Check BUSY, wiring and supply before reset."));
    return false;
  }
  const uint32_t slept = sessionMs();
  dashboardState.displayed(slept);
  if (updateFooter) dashboardState.restoreAfterUpdate(dashboardState.view);
  const uint32_t completed = currentTime();
  diagnostics.refreshed(completed, display.epd2.refreshMs);
  const uint32_t bound = history::sleepBound(session.epoch, slept - session.syncedAt, session.queryMs);
#if HA_EINK_ESP32
  const bool saved = (!bound && !batteryLow) || refreshHistory.complete(bound, batteryLow);
#else
  const bool saved = !bound || refreshHistory.complete(bound);
#endif
  if (!saved) Serial.println(F("Frame history write failed. Check storage."));
  else if (!bound) Serial.println(F("No reliable sleep time. Next boot uses full waits."));
  else Serial.println("Panel sleep time saved.");
  Serial.print("Frame complete ms=");
  Serial.println(sessionMs() - now);
  reportMemory();
  return saved && bound;
}

bool serviceDiagnostics() {
  const uint32_t now = sessionMs();
  diagnostics.tick(now, dashboardState.mode, dashboardState.paused());
  if (!diagnostics.due(now)) return true;
  float temperature;
  if (!readMcuTemperature(temperature)) temperature = NAN;
  char payload[Diagnostics::stateSize];
#if HA_EINK_ESP32
  dashboardState.observeBattery(readBatteryVoltage());
  const auto sensor = movement.idle();
  diagnostics.movement.present = sensor.address != 0;
  diagnostics.movement.interruptEnabled = sensor.interruptEnabled;
  diagnostics.movement.pinEnabled = tapPinReady;
  diagnostics.movement.int1High = tapPinReady && tapWake::asserted();
#endif
  const size_t size = diagnostics.state(payload, temperature, WiFi.RSSI(), freeMemory(),
                                        climate.celsius, climate.humidity, dashboardState.batteryVoltage);
  // endMessage() polls for PUBACK and can dispatch a newer snapshot.
  // Keep telemetry outside that callback and never retain live readings.
  if (!publish(diagnostics.stateTopic, payload, size, false)) {
    Serial.println(F("MQTT diagnostics failed, reconnecting"));
    return false;
  }
  diagnostics.pending = false;
  diagnostics.publishedMs = now;
  Serial.println("Diagnostics sent");
  return true;
}

void stopRadio() {
  if (power::windowed) {
    Serial.println(radio::powerDown() ? "Wi-Fi mode 0 confirmed" :
                                       "Wi-Fi shutdown unconfirmed");
  }
}

void networkFailure(bool joinTimeout = false) {
  // A broken MQTT socket can also mean the radio lost its association.
  // Check before deliberately powering it off for backoff.
  dashboardState.failure = joinTimeout || !stationReady() ? Outage::NoWiFi
                                                         : Outage::NoHomeAssistant;
  // Close even an incompletely opened socket. No MQTT DISCONNECT on a
  // failed session, so the broker can publish the offline will.
  network.stop();
  bool slowRetry = dashboardState.paused();
#if HA_EINK_OTA
  neoOta::inbox = {};
  // A trial boot has only 90 seconds to confirm a telemetry ACK.
  if (neoOta::verifying) slowRetry = false;
#endif
  stopRadio();
  session.discoveryPending = true;
  schedule.failure(sessionMs(), slowRetry);
  Serial.print("Network retry ms=");
  Serial.println(schedule.waitMs(sessionMs()));
}

#if HA_EINK_OTA
// A one-off connection after a successful OTA screen. Don't subscribe or
// dispatch another update while the installer owns the network.
bool reconnectInstaller() {
  radio::start(SECRET_SSID, SECRET_PASS);
  const uint32_t start = millis();
  while (!radio::ready()) {
    if (millis() - start >= power::joinMs) return false;
    delay(50);
  }
  return openMqtt();
}
#endif

void serviceNetwork(bool hold, bool manualDue) {
  using power::Phase;
#if HA_EINK_OTA
  neoOta::serialInput();
#else
  if (Serial.available() && Serial.read() == 'r') schedule.replay = true;
#endif
  const uint32_t now = sessionMs();
  if (!schedule.canRun(now, hold, manualDue)) return;

  switch (schedule.phase) {
    case Phase::Idle:
    case Phase::Backoff:
      schedule.join(now);
      Serial.println("Connecting Wi-Fi");
      if (power::windowed || !radio::ready()) radio::start(SECRET_SSID, SECRET_PASS);
      schedule.checkAgain(sessionMs());
      return;

    case Phase::Joining:
      if (power::windowed && manualDue) {
        // A gesture during association can draw the cached snapshot now.
        stopRadio();
        schedule.interruptJoin(sessionMs());
        return;
      }
      if (!stationReady()) {
        if (schedule.joinExpired(sessionMs())) networkFailure(true);
        else schedule.checkAgain(sessionMs());
        return;
      }
      schedule.replay = false;  // a new subscription always requests replay
      if (!connectBroker()) return networkFailure();
      schedule.subscribed(sessionMs());
      break;

    case Phase::Receiving:
      if (!mqtt.connected()) return networkFailure();
      if (!power::windowed) {
        syncClock(kDayMs / 4);
        if (waitingForClock && currentTime()) {
          waitingForClock = false;
          schedule.replay = true;
        }
      }
      if (schedule.replay) {
        schedule.replay = false;
        schedule.received = false;
        if (!subscribeSnapshot()) return networkFailure();
        schedule.subscribed(sessionMs());
      }
      break;

    case Phase::Disconnecting: {
      stopRadio();
      const uint32_t stopped = sessionMs();
      schedule.sleep(stopped, utcAt(stopped), (stopped - session.syncedAt) % 1000,
                     dashboardState.sample.ts, dashboardState.paused());
      // Reconnect once on a mode change to rediscover before sleeping.
      // This also keeps discovery ahead of subscription on small boards.
      if (session.discoveryPending) schedule.replay = true;
      Serial.print("Next window ms=");
      Serial.println(schedule.waitMs(stopped));
      return;
    }
  }

  mqtt.poll();
  if (!mqtt.connected()) return networkFailure();
  if (power::windowed && schedule.waitForSnapshot(sessionMs(), currentTime(),
                                                 dashboardState.sample.ts, manualDue,
                                                 dashboardState.paused())) return;
#if HA_EINK_OTA
  if (power::windowed && !manualDue && neoOta::inbox.waiting(sessionMs())) {
    schedule.checkAgain(sessionMs());
    return;
  }
#endif
  dashboardState.tick(sessionMs());
  if (!serviceDiagnostics()) return networkFailure();
#if HA_EINK_OTA
  switch (neoOta::check(renderPanel, reconnectInstaller)) {
    case neoOta::Result::Lost: return networkFailure();
    case neoOta::Result::Disconnected:
      schedule.failure(sessionMs());  // report the terminal result on a short reconnect
      return;
    default: break;
  }
#endif
  // Recovery can bring back the very same retained snapshot. Clear the
  // failure even when the decoder correctly classifies it as a duplicate.
  dashboardState.failure = Outage::None;
  schedule.success();  // both subscription and telemetry succeeded
  if (power::windowed || session.discoveryPending) {
#if HA_EINK_OTA
    neoOta::inbox = {};
#endif
    mqtt.stop();  // DISCONNECT suppresses the will during intentional sleep
    schedule.disconnect(sessionMs());
  } else {
    schedule.checkAgain(sessionMs());
  }
}

void loop() {
  static bool warned = false;
  if (power::sleepCpu && !processor.available() && !warned) {
    Serial.println("Processor sleep unavailable. Using active delays.");
    warned = true;
  }
  const bool wasActive = movement.active();
  serviceMovement();
  const uint32_t now = sessionMs();
  // Give an in-progress knock group time to finish before starting a
  // blocking operation. Bound this deferral even on a vibrating frame.
  static uint32_t groupStart = 0;
  if (!wasActive && movement.active()) groupStart = now;
  const bool hold = movement.active() && now - groupStart < 1600;
  bool manualDue = !diagnostics.fault && dashboardState.manualPending() && dashboardState.due(now);
#if HA_EINK_OTA
  // A tap cannot postpone the first authenticated check-in during a trial boot.
  if (neoOta::verifying) manualDue = false;
#endif
  currentTime();  // expire the sync even during long network outages
  diagnostics.tick(now, dashboardState.mode, dashboardState.paused());
  if (!hold) serviceSensors(false);
  serviceNetwork(hold, manualDue);
  // Finish the short communication window before the long panel cycle.
  bool panelAllowed = schedule.offline() || !power::windowed;
#if HA_EINK_OTA
  if (neoOta::verifying) panelAllowed = false;
#endif
  servicePanel(!hold && panelAllowed);

  const uint32_t end = sessionMs();
  uint32_t wait = movement.remainingMs(end);
#if HA_EINK_ESP32
  // The LED timer coalesces during sleep. Keep its one-second cue visible.
  if (feedback.active()) wait = power::earlier(wait, 40);
  if (!processor.canSleep() || !power::windowed) wait = power::earlier(wait, 1000);
#else
  wait = power::earlier(wait, 1000);  // serial replay
#endif
  if (!hold) {
    wait = power::earlier(wait, schedule.waitMs(end));
    wait = power::earlier(wait, power::remaining(end, session.lastThermo, power::thermoMs));
    if (!diagnostics.fault && panelAllowed)
      wait = power::earlier(wait, dashboardState.nextEventMs(end));
  }
#if HA_EINK_ESP32
  const bool listen = movement.waitingForInterrupt();
  if (allowDeepSleep && processor.canSleep() &&
#if HA_EINK_OTA
      !neoOta::verifying &&
#endif
      deepSleep::eligible(schedule, wait, movement.active(), feedback.active(),
                          WiFi.getMode() == WIFI_OFF)) {
    Serial.print("Deep sleep ms=");
    Serial.println(wait);
    Serial.flush();
    const uint64_t rtc = rtcMillis();
    if (rtc && holdPanelPins()) {
      checkpoint.save(session, movement.idle(), sessionMs(), rtc, wait);
      processor.tryDeepSleep(wait, listen);
      checkpoint.marker = 0;
    }
    releasePanelPins();
  }
  processor.sleepFor(wait, listen);
#else
  processor.sleepFor(wait);
#endif
}
