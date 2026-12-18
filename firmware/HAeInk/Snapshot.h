#pragma once

#include <stdint.h>

enum class Screen { Waiting, Fresh, Stale };
enum class View { Dashboard, Entries };
constexpr int16_t kUnknown = -32768;
constexpr uint32_t kEarliestEpoch = 1704067200UL;  // 2024-01-01 UTC
constexpr unsigned kMaxPayload = 1024;

// Owned values survive both the MQTT callback and the JSON document.
// Empty strings and kUnknown represent explicit nulls from Home Assistant.
struct Snapshot {
  uint32_t ts;
  char date[41], time[17], condition[33];
  // Temperatures are signed counts of quarter degrees Celsius after decoding.
  int16_t outdoor;
  int16_t forecast[2][2];  // today, tomorrow: high and low
  int16_t rooms[3][2];     // kitchen, lab, garage: temperature and whole % RH
  char doors[4][7];        // front, side, back and fridge
  char locks[3][10];       // front, side and back
  char lights[2][4];       // plants and I Love Lamp
  bool garageLit;          // true only when the garage sensor detects light
  char footer[48];         // optional main dashboard message from Home Assistant
  char week[8];            // Sunday first: . ordinary, T trash, R recycling, B both
  uint8_t weekday;         // HA's local day, 0 = Sunday, valid when week is set
  char shortDate[9];       // optional compact date beside the weekday boxes
  bool paused;             // retained hold command; only ts is meaningful
};
