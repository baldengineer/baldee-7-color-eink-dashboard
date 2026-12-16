// USB-powered Home Assistant dashboard. Stage arduino_secrets.h outside
// the repository. The panel wiring and network settings match phases 1 and 2.
#include <WiFiS3.h>
#include <WiFiUdp.h>
#include <ArduinoMqttClient.h>
#include <Wire.h>
#include "DashboardState.h"
#include "Decode.h"
#include "Diagnostics.h"
#include "McuTemperature.h"
#include "FrameClimate.h"
#include "Thermo.h"
#include "Movement.h"
#include "TapFeedback.h"
#include "RefreshFlash.h"
#include "Panel.h"
#include "arduino_secrets.h"

#if MQTT_TLS
WiFiSSLClient network;
#else
WiFiClient network;
#endif
MqttClient mqtt(network);
constexpr char kTopic[] = "eink/home/v1/snapshot";
constexpr uint32_t kMaxRetryMs = 300000;
uint32_t failedMs = 0, retryMs = 0;
DashboardState dashboardState;
Diagnostics diagnostics;
Thermo thermo;
FrameClimate climate;
Movement movement;
TapFeedback feedback;
RefreshFlash dataFlash;
history::Log<RefreshFlash> refreshHistory(dataFlash);
uint32_t savedSleep = 0;
bool waitingForClock = false;

// On the Renesas Uno core, the heap grows upward and the main stack
// downward. This is a point-in-time gap, not a stack high-water mark.
extern "C" void* _sbrk(int);
int32_t freeMemory() {
  return int32_t(__get_MSP() - uintptr_t(_sbrk(0)));
}

void reportMemory() {
  Serial.print("Stack/heap gap bytes=");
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
      delay(40);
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

uint32_t currentTime() {
  const uint32_t elapsed = millis() - syncedAt;
  if (elapsed >= kDayMs) epoch = 0;
  return epoch ? epoch + elapsed / 1000 : 0;
}

void syncClock(uint32_t maxAgeMs) {
  static uint32_t triedAt = 0;
  if (currentTime() && millis() - syncedAt < maxAgeMs) return;
  if (triedAt && millis() - triedAt < 60000) return;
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
    Serial.println("Clock sync failed, retry in 60 s");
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
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Connecting Wi-Fi");
    const int status = WiFi.begin(SECRET_SSID, SECRET_PASS);
    if (status != WL_CONNECTED) {
      Serial.print("Wi-Fi status=");
      Serial.println(status);
      return false;
    }
  }
  Serial.println("Wi-Fi connected");
  if (WiFi.localIP() == IPAddress(0, 0, 0, 0)) {
    Serial.println("Wi-Fi waiting for DHCP");
    return false;
  }
  syncClock(kDayMs / 4);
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
    mqtt.stop();
    return false;
  }
  // Send discovery before subscribing so the snapshot decoder never needs
  // memory while the larger discovery buffer is on the stack.
  if (!discoverDevice() || !subscribeSnapshot() ||
      !publish(diagnostics.availabilityTopic, "online", 6, true)) {
    Serial.println("MQTT discovery or subscription failed");
    network.stop();  // close without DISCONNECT so the broker sends the will
    return false;
  }
  diagnostics.pending = true;
  Serial.println("MQTT connected. Diagnostics registered. Send r to request retained replay.");
  return true;
}

void storageFault() {
  diagnostics.fault = true;
  diagnostics.pending = true;
  Serial.println("FAULT display stopped. Unable to verify refresh history.");
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("Uno R4 WiFi / HA eInk dashboard");
  Serial.print("Wi-Fi bridge firmware: ");
  Serial.println(WiFi.firmwareVersion());
  Wire1.begin();  // the Uno R4 WiFi's 3.3 V Qwiic connector
  Wire1.setWireTimeout(10000);
  if (!feedback.begin()) Serial.println("LED matrix unavailable");
  switch (dataFlash.begin() ? refreshHistory.load(savedSleep) : history::Status::Error) {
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

void scheduleRetry() {
  failedMs = millis();
  retryMs = retryMs ? retryMs * 2 : 5000;
  if (retryMs > kMaxRetryMs) retryMs = kMaxRetryMs;
  Serial.print("Retry in seconds: ");
  Serial.println(retryMs / 1000);
}

void serviceMqtt() {
  if (!mqtt.connected()) {
    if (millis() - failedMs < retryMs) return;
    if (!connectBroker()) {
      scheduleRetry();
      return;
    }
  }

  bool replay = Serial.available() && Serial.read() == 'r';
  syncClock(kDayMs / 4);
  if (waitingForClock && currentTime()) {
    waitingForClock = false;
    replay = true;
  }
  if (replay && !subscribeSnapshot()) return;
  mqtt.poll();
}

void serviceThermo(bool drawing) {
  static bool sampled = false;
  static uint32_t last = 0;
  const uint32_t age = millis() - last;
  if (sampled && age < (drawing ? 1000UL : 60000UL)) return;
  float celsius = NAN, humidity = NAN;
  const bool ok = thermo.read(celsius, humidity);
  if (!sampled || ok != isfinite(climate.celsius)) {
    Serial.println(ok ? "Modulino Thermo ready" : "Modulino Thermo unavailable");
    diagnostics.pending = true;
  }
  sampled = true;
  last = millis();
  climate.record(last, celsius, humidity);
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

void servicePanel() {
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
  const bool drawing = !diagnostics.fault && dashboardState.due(now);
  // Bound oscillator drift in the saved UTC estimate without polling NTP
  // continuously. A failed sync never holds the frame for a retry.
  if (drawing && mqtt.connected()) syncClock(180000);
  serviceThermo(drawing);
  if (!drawing) return;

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

void serviceDiagnostics() {
  const uint32_t now = millis();
  diagnostics.tick(now, dashboardState.mode);
  if (!diagnostics.due(now) || !mqtt.connected()) return;
  float temperature;
  if (!readMcuTemperature(temperature)) temperature = NAN;
  char payload[Diagnostics::stateSize];
  const size_t size = diagnostics.state(payload, temperature, WiFi.RSSI(), freeMemory(),
                                        climate.celsius, climate.humidity);
  // endMessage() polls for PUBACK and can dispatch a newer snapshot.
  // Keep telemetry outside that callback and never retain live readings.
  if (!publish(diagnostics.stateTopic, payload, size, false)) {
    Serial.println("MQTT diagnostics failed, reconnecting");
    network.stop();
    scheduleRetry();
    return;
  }
  retryMs = 0;  // both subscription and telemetry succeeded
  diagnostics.pending = false;
  diagnostics.publishedMs = now;
  Serial.println("Diagnostics sent");
}

void loop() {
  serviceMovement();
  serviceMqtt();
  servicePanel();  // also runs while offline or waiting for a reconnect
  serviceDiagnostics();
  delay(30);
}
