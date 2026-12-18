#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum class Outage { None, NoWiFi, NoHomeAssistant };

// Keep the station addresses after the radio powers down. The panel may
// draw much later, including after a deep-sleep wake.
struct StationAddress {
  uint8_t ip[4]{}, mac[6]{};

  bool hasIP() const { return ip[0] || ip[1] || ip[2] || ip[3]; }
  static bool validMAC(const uint8_t (&bytes)[6]) {
    const uint8_t empty[6]{};
    return memcmp(bytes, empty, sizeof(bytes)) != 0;
  }

  bool updateMAC(const uint8_t (&bytes)[6]) {
    if (!validMAC(bytes)) return false;
    memcpy(mac, bytes, sizeof(mac));
    return true;
  }

  bool sameAs(const StationAddress& other) const {
    return !memcmp(ip, other.ip, sizeof(ip)) && !memcmp(mac, other.mac, sizeof(mac));
  }

  void format(char (&ipv4)[16], char (&hardware)[18]) const {
    if (hasIP()) snprintf(ipv4, sizeof(ipv4), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    else strcpy(ipv4, "Unavailable");
    if (validMAC(mac))
      snprintf(hardware, sizeof(hardware), "%02X:%02X:%02X:%02X:%02X:%02X",
               mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    else strcpy(hardware, "Unavailable");
  }
};
