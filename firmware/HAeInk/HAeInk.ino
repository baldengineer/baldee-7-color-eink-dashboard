// USB-powered Home Assistant dashboard. Stage arduino_secrets.h outside
// the repository. The panel wiring and network settings match phases 1 and 2.
#include <WiFiS3.h>
#include <WiFiUdp.h>
#include <ArduinoMqttClient.h>
#include "DashboardState.h"
#include "Decode.h"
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
DashboardState dashboardState;
bool waitingForClock = false;

// On the Renesas Uno core, the heap grows upward and the main stack
// downward. This is a point-in-time gap, not a stack high-water mark.
extern "C" void* _sbrk(int);
void reportMemory() {
  Serial.print("Stack/heap gap bytes=");
  Serial.println(int32_t(__get_MSP() - uintptr_t(_sbrk(0))));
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
      epoch -= 2208988800UL;  // NTP 1900 epoch to Unix 1970 epoch
      break;
    }
  }
  udp.stop();
  return epoch >= kEarliestEpoch ? epoch : 0;
}

uint32_t epoch = 0, syncedAt = 0;

uint32_t currentTime() {
  const uint32_t elapsed = millis() - syncedAt;
  if (elapsed >= kDayMs) epoch = 0;
  return epoch ? epoch + elapsed / 1000 : 0;
}

void syncClock() {
  static uint32_t triedAt = 0;
  if (currentTime() && millis() - syncedAt < kDayMs / 4) return;
  if (triedAt && millis() - triedAt < 60000) return;
  triedAt = millis();
  const uint32_t result = queryTime();
  if (result) {
    epoch = result;
    syncedAt = millis();
    Serial.println("Clock synchronized via NTP");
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
        mqtt.stop();
        break;
      }
    }
    return;
  }
  if (mqtt.read(payload, size) != size) {
    Serial.println("REJECT incomplete message");
    mqtt.stop();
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
    mqtt.stop();
    return false;
  }
  Serial.print("Subscribed ");
  Serial.print(kTopic);
  Serial.print(" qos=");
  Serial.println(mqtt.subscribeQoS());
  return true;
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
  syncClock();
  byte mac[6] = {};
  WiFi.macAddress(mac);
  char id[24];
  snprintf(id, sizeof(id), "eink-%02x%02x%02x%02x%02x%02x",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  mqtt.setId(id);
  if (!mqtt.connect(MQTT_HOST, MQTT_PORT)) {
    Serial.print("MQTT connect error=");
    Serial.println(mqtt.connectError());
    mqtt.stop();
    return false;
  }
  Serial.println("MQTT connected. Send r to request retained replay.");
  return subscribeSnapshot();
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("Uno R4 WiFi / HA eInk dashboard");
  Serial.print("Wi-Fi bridge firmware: ");
  Serial.println(WiFi.firmwareVersion());
  mqtt.setCleanSession(true);
  mqtt.setUsernamePassword(MQTT_USER, MQTT_PASS);
  mqtt.setKeepAliveInterval(120000UL);
  mqtt.setConnectionTimeout(10000UL);
  mqtt.onMessage(receiveSnapshot);
}

void serviceMqtt() {
  static uint32_t failedMs = 0, retryMs = 0;
  if (!mqtt.connected()) {
    if (millis() - failedMs < retryMs) return;
    if (!connectBroker()) {
      failedMs = millis();
      retryMs = retryMs ? retryMs * 2 : 5000;
      if (retryMs > kMaxRetryMs) retryMs = kMaxRetryMs;
      Serial.print("Retry in seconds: ");
      Serial.println(retryMs / 1000);
      return;
    }
    retryMs = 0;
  }

  bool replay = Serial.available() && Serial.read() == 'r';
  syncClock();
  if (waitingForClock && currentTime()) {
    waitingForClock = false;
    replay = true;
  }
  if (replay && !subscribeSnapshot()) return;
  mqtt.poll();
}

void servicePanel() {
  static bool fault = false;
  if (fault) return;
  const uint32_t now = millis();
  const Screen previous = dashboardState.mode;
  dashboardState.tick(now);
  if (previous != dashboardState.mode) Serial.println("STALE no fresh sample for 35 min");

  static uint32_t nextReport = 0;
  if (now < kGuardMs && now >= nextReport) {
    Serial.print("Boot guard remaining s=");
    Serial.println((kGuardMs - now + 999) / 1000);
    nextReport = now + 30000;
  }
  if (!dashboardState.due(now)) return;

  // Only serviceMqtt() changes the sample. It cannot run during a frame.
  const Screen mode = dashboardState.mode;
  Serial.print("Frame ");
  Serial.print(mode == Screen::Fresh ? "FRESH" : mode == Screen::Stale ? "STALE" : "WAITING");
  Serial.print(" ts=");
  Serial.println(dashboardState.sample.ts);
  if (!showFrame(dashboardState.sample, mode)) {
    fault = true;
    Serial.println("FAULT display stopped. Check BUSY, wiring and supply before reset.");
    return;
  }
  dashboardState.displayed(millis());
  Serial.print("Frame complete ms=");
  Serial.println(millis() - now);
  reportMemory();
}

void loop() {
  serviceMqtt();
  servicePanel();  // also runs while offline or waiting for a reconnect
  delay(30);
}
