// Home Assistant dashboard. Stage arduino_secrets.h outside the repository.
#include "arduino_secrets.h"
#include <Wire.h>
#include "PowerSchedule.h"
#if defined(ARDUINO_FEATHER_ESP32)
#include "Huzzah32.h"
#include "HuzzahBattery.h"
SET_LOOP_TASK_STACK_SIZE(16384);  // discovery buffer plus TLS call stack
#elif defined(ARDUINO_UNOWIFIR4)
#include "UnoR4.h"
#else
#error "Select Arduino UNO R4 WiFi or Adafruit ESP32 Feather (original HUZZAH32)"
#endif
#include <WiFiUdp.h>
#include <ArduinoMqttClient.h>
#include "DashboardState.h"
#include "Decode.h"
#include "Diagnostics.h"
#include "FrameClimate.h"
#include "Thermo.h"
#include "Movement.h"
#include "Panel.h"

MqttClient mqtt(network);
constexpr char kTopic[] = "eink/home/v1/snapshot";
ProcessorPower processor;
power::Schedule schedule;
DashboardState dashboardState;
Diagnostics diagnostics;
Thermo thermo;
FrameClimate climate;
Movement movement;
TapFeedback feedback;
uint32_t savedSleep = 0;
bool waitingForClock = false;
bool discoveryPending = true;
uint32_t discoveredAt = 0;

void reportMemory() {
  Serial.print(kMemoryLabel);
  Serial.println(freeMemory());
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
#if defined(ARDUINO_FEATHER_ESP32)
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

uint32_t epoch = 0, syncedAt = 0, queryMs = 0;

uint32_t utcAt(uint32_t now) {
  const uint32_t elapsed = now - syncedAt;
  if (elapsed >= kDayMs) epoch = 0;
  return epoch ? epoch + elapsed / 1000 : 0;
}

uint32_t currentTime() { return utcAt(millis()); }

void syncClock(uint32_t maxAgeMs) {
  static uint32_t triedAt = 0;
  if (currentTime() && millis() - syncedAt < maxAgeMs) return;
  if (triedAt && millis() - triedAt < power::clockRetryMs) return;
  triedAt = millis();
  const uint32_t result = queryTime();
  if (result) {
    epoch = result;
    syncedAt = millis();
    queryMs = syncedAt - triedAt;
    Serial.println("Clock synchronized via NTP");
    if (savedSleep) {
      if (result < savedSleep || queryMs > 5000) {
        Serial.println("Future sleep bound or slow sync. Keeping boot waits.");
      } else {
        const uint32_t age = history::safeAge(savedSleep, result);
        dashboardState.recover(syncedAt, age);
        Serial.print("Recovered panel rest s>=");
        Serial.println(age);
      }
      savedSleep = 0;
    }
  } else {
    Serial.println("Clock sync failed. Will retry while online.");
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
    Serial.println("REJECT unexpected topic or payload size");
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
    Serial.println("REJECT malformed JSON or invalid v1 fields");
    return;
  }
  const uint32_t now = currentTime();
  const Verdict result = dashboardState.accept(next, now, millis());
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
      Serial.println(" UNVERIFIED, will request retained replay");
      return;
    case Verdict::Future: Serial.println(" REJECT future timestamp"); return;
    case Verdict::Older: Serial.println(" REJECT out of order"); return;
    case Verdict::Duplicate: Serial.println(" DUPLICATE"); return;
    case Verdict::Stale: Serial.println(" STALE"); return;
    case Verdict::Fresh: Serial.println(" FRESH"); break;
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

bool discoverDevice() {
  char config[Diagnostics::configSize];
  const size_t size = diagnostics.discovery(config);
  return publish(diagnostics.configTopic, config, size, true);
}

bool connectBroker() {
  Serial.println("Wi-Fi connected");
  // Re-anchor to UTC in scheduled windows without waking just for NTP.
  syncClock(kGuardMs);
#if defined(ARDUINO_FEATHER_ESP32) && MQTT_TLS
  // mbedTLS checks the broker certificate against the ESP32 system clock.
  const timeval utc{static_cast<time_t>(currentTime()), 0};
  if (!utc.tv_sec || settimeofday(&utc, nullptr) != 0) {
    Serial.println("Waiting for NTP before MQTT TLS");
    return false;
  }
#endif
  byte mac[6] = {};
  WiFi.macAddress(mac);
  // A failed WiFiS3 query can leave the buffer untouched. Never register a
  // second, all-zero device in Home Assistant if the modem didn't answer.
  const byte emptyMac[6] = {};
  if (memcmp(mac, emptyMac, sizeof(mac)) == 0) {
    Serial.println("Wi-Fi MAC unavailable");
    return false;
  }
  diagnostics.identify(mac);
  mqtt.setId(diagnostics.id);
  mqtt.beginWill(diagnostics.availabilityTopic, 7, true, 1);
  mqtt.print("offline");
  mqtt.endWill();
  if (!mqtt.connect(MQTT_HOST, MQTT_PORT)) {
    Serial.print("MQTT connect error=");
    Serial.println(mqtt.connectError());
    return false;
  }
  // Retained discovery survives intentional disconnects. Send it before
  // subscribing, so the decoder never shares the larger config buffer.
  if (discoveryPending || millis() - discoveredAt >= kDayMs) {
    if (!discoverDevice()) {
      Serial.println("MQTT discovery failed");
      return false;
    }
    discoveryPending = false;
    discoveredAt = millis();
  }
  waitingForClock = false;
  if (!subscribeSnapshot() ||
      !publish(diagnostics.availabilityTopic, "online", 6, true)) {
    Serial.println("MQTT subscription or availability failed");
    return false;
  }
  diagnostics.pending = true;
  Serial.println("MQTT connected. Send r to request retained replay.");
  return true;
}

void storageFault() {
  diagnostics.fault = true;
  diagnostics.pending = true;
  Serial.println("FAULT display stopped. Unable to verify refresh history.");
}

void setup() {
  Serial.begin(115200);
  if (power::sleepCpu) processor.begin();
  processor.sleepFor(2000);
  beginBoard();
#if defined(ARDUINO_FEATHER_ESP32) && HA_EINK_USE_INT1
  if (tapWake::begin()) {
    movement.useInterrupt(tapWake::asserted);
    Serial.println("Movement INT1 enabled on A1 (GPIO 25)");
  } else {
    Serial.println("Movement INT1 unavailable. Falling back to polling.");
  }
#endif
  Serial.print("Check-in seconds=");
  Serial.println(power::updateSeconds);
  Serial.println(power::windowed ? "Windowed Wi-Fi" : "Continuous Wi-Fi");
  display.epd2.setBusyCallback([](const void*) { processor.sleepFor(1); });
  if (!feedback.begin(power::continuousScan)) Serial.println("Tap feedback unavailable");
  switch (loadHistory(savedSleep)) {
    case history::Status::Valid: Serial.println("Saved panel time. Awaiting NTP."); break;
    case history::Status::Empty: Serial.println("No panel history. Using boot waits."); break;
    case history::Status::Invalid: Serial.println("Invalid panel history. Using boot waits."); break;
    case history::Status::Incomplete: Serial.println("Undated or interrupted frame. Using boot waits."); break;
    case history::Status::Error: storageFault(); break;
  }
  mqtt.setCleanSession(true);
  mqtt.setUsernamePassword(MQTT_USER, MQTT_PASS);
  mqtt.setKeepAliveInterval(120000UL);
  mqtt.setConnectionTimeout(10000UL);
  mqtt.onMessage(receiveSnapshot);
}

uint32_t lastThermo = 0;
void serviceThermo(bool drawing) {
  static bool sampled = false;
  const uint32_t age = millis() - lastThermo;
  if (sampled && age < (drawing ? 1000UL : power::thermoMs)) return;
  float celsius = NAN, humidity = NAN;
  const bool ok = thermo.read(celsius, humidity);
  if (!sampled || ok != isfinite(climate.celsius)) {
    Serial.println(ok ? "Modulino Thermo ready" : "Modulino Thermo unavailable");
    diagnostics.pending = true;
  }
  sampled = true;
  lastThermo = millis();
  climate.record(lastThermo, celsius, humidity);
}

void serviceMovement() {
  const Gesture gesture = movement.poll(millis());
  if (gesture == Gesture::None) return;
  if (diagnostics.fault) {
    feedback.blink(TapFeedback::Cue::Wait);
    return;
  }
  const uint32_t now = millis();
  const bool deferred = gesture == Gesture::Double ? dashboardState.toggleView(now)
                                                  : dashboardState.requestRefresh(now);
  feedback.blink(deferred ? TapFeedback::Cue::Wait : TapFeedback::Cue::Ready);
  if (gesture == Gesture::Triple) Serial.println("Triple tap: refresh requested");
  else Serial.println(dashboardState.view == View::Entries ?
                      "Double tap: entries selected" : "Double tap: dashboard selected");
}

void servicePanel(bool canStart) {
  const uint32_t now = millis();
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
  serviceThermo(true);

  // All 28 pages use the same local readings and Home Assistant sample.
  dashboardState.tick(millis());
  const Screen mode = dashboardState.mode;
  Serial.println(dashboardState.view == View::Entries ? "View entries" : "View dashboard");
  Serial.print("Frame ");
  Serial.print(mode == Screen::Fresh ? "FRESH" : mode == Screen::Stale ? "STALE" : "WAITING");
  Serial.print(" ts=");
  Serial.println(dashboardState.sample.ts);
  savedSleep = 0;
  if (!refreshHistory.startFrame()) {
    storageFault();
    return;
  }
  if (!showFrame(dashboardState.sample, mode, dashboardState.view, climate)) {
    diagnostics.fault = true;
    diagnostics.pending = true;
    Serial.println("FAULT display stopped. Check BUSY, wiring and supply before reset.");
    return;
  }
  const uint32_t slept = millis();
  dashboardState.displayed(slept);
  const uint32_t completed = currentTime();
  diagnostics.refreshed(completed, display.epd2.refreshMs);
  const uint32_t bound = history::sleepBound(epoch, slept - syncedAt, queryMs);
  if (!bound) Serial.println("No reliable sleep time. Next boot uses full waits.");
  else if (!refreshHistory.complete(bound)) Serial.println("Sleep time write failed. Check data flash.");
  else Serial.println("Panel sleep time saved.");
  Serial.print("Frame complete ms=");
  Serial.println(millis() - now);
  reportMemory();
}

bool serviceDiagnostics() {
  const uint32_t now = millis();
  diagnostics.tick(now, dashboardState.mode);
  if (!diagnostics.due(now)) return true;
  float temperature;
  if (!readMcuTemperature(temperature)) temperature = NAN;
  char payload[Diagnostics::stateSize];
#if defined(ARDUINO_FEATHER_ESP32)
  const float batteryVoltage = readBatteryVoltage();
#else
  const float batteryVoltage = NAN;
#endif
  const size_t size = diagnostics.state(payload, temperature, WiFi.RSSI(), freeMemory(),
                                        climate.celsius, climate.humidity, batteryVoltage);
  // endMessage() polls for PUBACK and can dispatch a newer snapshot.
  // Keep telemetry outside that callback and never retain live readings.
  if (!publish(diagnostics.stateTopic, payload, size, false)) {
    Serial.println("MQTT diagnostics failed, reconnecting");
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

void networkFailure() {
  // Close even an incompletely opened socket. No MQTT DISCONNECT on a
  // failed session, so the broker can publish the offline will.
  network.stop();
  stopRadio();
  discoveryPending = true;
  schedule.failure(millis());
  Serial.print("Network retry ms=");
  Serial.println(schedule.waitMs(millis()));
}

void serviceNetwork(bool hold, bool manualDue) {
  using power::Phase;
  if (Serial.available() && Serial.read() == 'r') schedule.replay = true;
  const uint32_t now = millis();
  if (!schedule.canRun(now, hold, manualDue)) return;

  switch (schedule.phase) {
    case Phase::Idle:
    case Phase::Backoff:
      schedule.join(now);
      Serial.println("Connecting Wi-Fi");
      if (power::windowed || !radio::ready()) radio::start(SECRET_SSID, SECRET_PASS);
      schedule.checkAgain(millis());
      return;

    case Phase::Joining:
      if (power::windowed && manualDue) {
        // A gesture during association can draw the cached snapshot now.
        stopRadio();
        schedule.interruptJoin(millis());
        return;
      }
      if (!radio::ready()) {
        if (schedule.joinExpired(millis())) networkFailure();
        else schedule.checkAgain(millis());
        return;
      }
      schedule.replay = false;  // a new subscription always requests replay
      if (!connectBroker()) return networkFailure();
      schedule.subscribed(millis());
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
        schedule.subscribed(millis());
      }
      break;

    case Phase::Disconnecting: {
      stopRadio();
      const uint32_t stopped = millis();
      schedule.sleep(stopped, utcAt(stopped), (stopped - syncedAt) % 1000,
                     dashboardState.sample.ts);
      Serial.print("Next window ms=");
      Serial.println(schedule.waitMs(stopped));
      return;
    }
  }

  mqtt.poll();
  if (!mqtt.connected()) return networkFailure();
  if (power::windowed && schedule.waitForSnapshot(millis(), currentTime(),
                                                 dashboardState.sample.ts, manualDue)) return;
  dashboardState.tick(millis());
  if (!serviceDiagnostics()) return networkFailure();
  schedule.success();  // both subscription and telemetry succeeded
  if (power::windowed) {
    mqtt.stop();  // DISCONNECT suppresses the will during intentional sleep
    schedule.disconnect(millis());
  } else {
    schedule.checkAgain(millis());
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
  const uint32_t now = millis();
  // Give an in-progress knock group time to finish before starting a
  // blocking operation. Bound this deferral even on a vibrating frame.
  static uint32_t groupStart = 0;
  if (!wasActive && movement.active()) groupStart = now;
  const bool hold = movement.active() && now - groupStart < 1600;
  const bool manualDue = !diagnostics.fault && dashboardState.manualPending() &&
                         dashboardState.due(now);
  currentTime();  // expire the sync even during long network outages
  diagnostics.tick(now, dashboardState.mode);
  if (!hold) serviceThermo(false);
  serviceNetwork(hold, manualDue);
  // Finish the short communication window before the long panel cycle.
  const bool panelAllowed = schedule.offline() || !power::windowed;
  servicePanel(!hold && panelAllowed);

  const uint32_t end = millis();
  uint32_t wait = movement.remainingMs(end);
#if defined(ARDUINO_FEATHER_ESP32)
  // The LED timer coalesces during sleep. Keep its one-second cue visible.
  if (feedback.active()) wait = power::earlier(wait, 40);
  if (!power::sleepCpu || !power::windowed) wait = power::earlier(wait, 1000);
#else
  wait = power::earlier(wait, 1000);  // serial replay
#endif
  if (!hold) {
    wait = power::earlier(wait, schedule.waitMs(end));
    wait = power::earlier(wait, power::remaining(end, lastThermo, power::thermoMs));
    if (!diagnostics.fault && panelAllowed)
      wait = power::earlier(wait, dashboardState.nextEventMs(end));
  }
#if defined(ARDUINO_FEATHER_ESP32)
  processor.sleepFor(wait, movement.waitingForInterrupt());
#else
  processor.sleepFor(wait);
#endif
}
