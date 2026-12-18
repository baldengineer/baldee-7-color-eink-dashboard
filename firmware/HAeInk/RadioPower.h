#pragma once

#include <string>
#ifdef ARDUINO
#include <WiFiS3.h>
#endif

// UNO R4 WiFi, Renesas core 1.6.0 and USB bridge 0.4.1. The modem is
// shared with WiFiClient and WiFiUDP. Only shorten its response timeout
// around local commands, never around DNS, TCP or TLS transactions.
namespace radio {
constexpr unsigned commandTimeoutMs = 1000;

inline void start(const char* ssid, const char* pass) {
  modem.begin();
  if (!modem.beginned) return;
  modem.timeout(commandTimeoutMs);
  // WiFi.begin sends WIFIMODE=1 and BEGINSTA before its polling loop.
  // Skip that loop. Its return value will indicate failure even when the
  // ESP is associating normally. The scheduler calls ready() until due.
  WiFi.setTimeout(0);
  WiFi.begin(ssid, pass);
  WiFi.setTimeout(10000);  // WiFiS3 default association timeout
  modem.timeout(MODEM_TIMEOUT);
}

inline bool ready(IPAddress* address = nullptr) {
  if (!modem.beginned) return false;
  modem.timeout(commandTimeoutMs);
  // Bridge 0.4.1 reports WL_CONNECTED on STA_CONNECTED, before GOT_IP.
  IPAddress ip(0, 0, 0, 0);
  if (WiFi.status() == WL_CONNECTED) ip = WiFi.localIP();
  modem.timeout(MODEM_TIMEOUT);
  if (address) *address = ip;
  return !(ip == IPAddress(0, 0, 0, 0));
}

// Close MQTT/TCP and any UDP sockets first. Neither WiFi.disconnect()
// nor WiFi.end() requests radio shutdown. Leave USB and the ESP CPU up.
inline bool powerDown() {
  if (!modem.beginned) return false;
  modem.timeout(commandTimeoutMs);
  WiFi.disconnect();  // voluntary leave, also a fallback if mode change fails
  // cmds_wifi_station.h ignores the return from WiFi.mode(WIFI_MODE_NULL).
  // Require the separate mode readback. A zero is the driver's reported
  // state, not a measurement of RF power or proof the ESP is asleep.
  std::string response;
  const bool stopped = modem.write("+WIFIMODE:", response, "AT+WIFIMODE=0\r\n") &&
                       modem.write("+WIFIMODE:", response, "AT+WIFIMODE?\r\n") &&
                       response == "0";
  modem.timeout(MODEM_TIMEOUT);
  return stopped;
}
}  // namespace radio
