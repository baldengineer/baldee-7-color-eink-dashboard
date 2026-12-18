// Phase 2: read-only MQTT bench test for the Uno R4 WiFi. Serial at 115200.
// Place arduino_secrets.h beside the staged copy outside the repository.
// It supplies SECRET_SSID, SECRET_PASS, MQTT_HOST, MQTT_PORT, MQTT_USER,
// MQTT_PASS and MQTT_TLS (1 for TLS, 0 for a plain TCP listener).
#include <WiFiS3.h>
#include <WiFiUdp.h>
#include <ArduinoMqttClient.h>
#include <ArduinoJson.h>
#include "arduino_secrets.h"

#if MQTT_TLS
WiFiSSLClient network;
#else
WiFiClient network;
#endif
MqttClient mqtt(network);
constexpr char kTopic[] = "eink/home/v1/snapshot";
constexpr uint32_t kStaleSeconds = 35 * 60;
constexpr uint32_t kEarliestEpoch = 1704067200UL;  // 2024-01-01 UTC
constexpr uint32_t kMaxRetryMs = 300000;

uint8_t payload[1024];
size_t pendingBytes = 0;
uint32_t lastTimestamp = 0;
uint32_t receivedMs = 0, validForMs = 0;
bool paused = false;
bool waitingForClock = false;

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

uint32_t networkTime() {
  static uint32_t epoch = 0, syncedAt = 0, triedAt = 0;
  constexpr uint32_t sixHours = 6UL * 60 * 60 * 1000;
  if (epoch && millis() - syncedAt >= 4 * sixHours) epoch = 0;
  if ((!epoch || millis() - syncedAt >= sixHours) &&
      (!triedAt || millis() - triedAt >= 60000)) {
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
  return epoch ? epoch + (millis() - syncedAt) / 1000 : 0;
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

  pendingBytes = 0;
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
  pendingBytes = size;
}

bool validText(JsonVariantConst value, size_t limit) {
  if (!value.is<const char*>()) return false;
  const char* s = value.as<const char*>();
  if (!*s || strlen(s) > limit) return false;
  for (; *s; ++s) {
    if (*s < ' ' || *s > '~') return false;
  }
  return true;
}

// Explicit null is a missing sensor. An omitted field is a schema error.
bool missing(JsonVariantConst value) {
  return !value.isUnbound() && value.isNull();
}

bool validNumber(JsonVariantConst value, int low, int high) {
  if (missing(value)) return true;
  return value.is<float>() && value.as<float>() >= low && value.as<float>() <= high;
}

bool validPair(JsonVariantConst pair, bool room) {
  return pair.is<JsonArrayConst>() && pair.size() == 2 &&
         validNumber(pair[0], -160, 160) &&
         (room ? validNumber(pair[1], 0, 100) : validNumber(pair[1], -160, 160));
}

bool validDoor(JsonVariantConst state) {
  return missing(state) || state == "open" || state == "closed";
}

bool validLight(JsonVariantConst state) {
  return missing(state) || state == "on" || state == "off";
}

bool validExtraStates(JsonVariantConst doors, JsonVariantConst lights) {
  if (doors["back"].isUnbound() && doors["fridge"].isUnbound() && lights.isUnbound())
    return true;  // original v1 snapshot
  return validDoor(doors["back"]) && validDoor(doors["fridge"]) &&
         validLight(lights["plants"]) && validLight(lights["i_love_lamp"]);
}

bool validLock(JsonVariantConst state) {
  return missing(state) || state == "locked" || state == "unlocked" ||
         state == "locking" || state == "unlocking" || state == "jammed" ||
         state == "open" || state == "opening";
}

bool validSnapshot(JsonVariantConst data) {
  if (!data["v"].is<int>() || data["v"] != 1 ||
      !data["ts"].is<uint32_t>() || data["ts"].as<uint32_t>() < kEarliestEpoch) return false;
  const auto hold = data["paused"];
  if (!hold.isUnbound()) return data.size() == 3 && hold.is<bool>() && hold.as<bool>();
  const auto weather = data["weather"];
  const auto rooms = data["rooms"];
  const auto doors = data["doors"];
  const auto locks = data["locks"];
  return validText(data["date"], 40) && validText(data["time"], 16) &&
         (missing(weather["condition"]) || validText(weather["condition"], 32)) &&
         validNumber(weather["temp_f"], -160, 160) &&
         validPair(weather["today"], false) && validPair(weather["tomorrow"], false) &&
         validPair(rooms["kitchen"], true) && validPair(rooms["lab"], true) &&
         validPair(rooms["garage"], true) &&
         (data["garage_lit"].isNull() || data["garage_lit"].is<bool>()) &&
         validDoor(doors["front"]) && validDoor(doors["side"]) &&
         validExtraStates(doors, data["lights"]) &&
         validLock(locks["front"]) && validLock(locks["side"]) && validLock(locks["back"]);
}

// This sketch is staged alone. Match Decode.h's rejection of trailing data.
struct SnapshotReader {
  const uint8_t* cursor;
  const uint8_t* end;
  int read() { return cursor < end ? *cursor++ : -1; }
  bool finished() {
    while (cursor < end) {
      const int c = read();
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r') return false;
    }
    return true;
  }
};

void checkSnapshot(size_t length) {
  JsonDocument data;
  SnapshotReader reader{payload, payload + length};
  if (deserializeJson(data, reader, DeserializationOption::NestingLimit(5)) ||
      !reader.finished() || !validSnapshot(data.as<JsonVariantConst>())) {
    Serial.println("REJECT malformed JSON or invalid v1 fields");
    return;
  }
  const uint32_t ts = data["ts"];
  const bool hold = data["paused"] | false;
  const uint32_t now = networkTime();
  Serial.print("Snapshot ts=");
  Serial.print(ts);
  if (now < kEarliestEpoch) {
    // The Uno can receive retained data before its network clock has synced.
    // Report diagnostic values without promoting them to a fresh sample.
    Serial.println(" UNVERIFIED clock unavailable, retrying");
    waitingForClock = true;
  } else {
    waitingForClock = false;
    if (ts > now && ts - now > 60) {
      Serial.println(" REJECT future timestamp");
      return;
    }
    if (ts < lastTimestamp) {
      Serial.println(" REJECT out of order");
      return;
    }
    const uint32_t age = ts < now ? now - ts : 0;
    Serial.print(" age_s=");
    Serial.print(age);
    // A scheduled publication and a zone transition can share a second.
    if (ts == lastTimestamp && hold == paused) {
      Serial.println(" DUPLICATE replay, freshness unchanged");
    } else if (hold) {
      lastTimestamp = ts;
      paused = true;
      validForMs = 0;
      Serial.println(" PAUSED until a fresh snapshot arrives");
    } else if (age >= kStaleSeconds) {
      if (!lastTimestamp) lastTimestamp = ts;
      Serial.println(" STALE ignored");
      return;
    } else {
      lastTimestamp = ts;
      paused = false;
      receivedMs = millis();
      validForMs = (kStaleSeconds - age) * 1000UL;
      Serial.println(" FRESH");
    }
  }
  if (!hold) {
    Serial.print("Home Assistant ");
    Serial.print(data["date"].as<const char*>());
    Serial.print(" ");
    Serial.println(data["time"].as<const char*>());
  }
  serializeJson(data, Serial);
  Serial.println();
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
  Serial.println("Uno R4 WiFi / MQTT snapshot test");
  Serial.print("Wi-Fi bridge firmware: ");
  Serial.println(WiFi.firmwareVersion());
  mqtt.setCleanSession(true);
  mqtt.setUsernamePassword(MQTT_USER, MQTT_PASS);
  mqtt.setKeepAliveInterval(120000UL);
  mqtt.setConnectionTimeout(10000UL);
  mqtt.onMessage(receiveSnapshot);
}

void loop() {
  static uint32_t failedMs = 0, retryMs = 0;
  delay(30);
  if (validForMs && millis() - receivedMs >= validForMs) {
    validForMs = 0;
    Serial.println("STALE no fresh snapshot for 35 minutes");
  }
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
  if (waitingForClock && networkTime()) {
    waitingForClock = false;
    replay = true;
  }
  if (replay && !subscribeSnapshot()) return;
  mqtt.poll();
  if (pendingBytes) {
    checkSnapshot(pendingBytes);
    pendingBytes = 0;
  }
}
