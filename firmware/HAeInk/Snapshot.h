#pragma once

#include <stdint.h>

enum class Screen { Waiting, Fresh, Stale };
enum class View { Dashboard, Entries };
constexpr int16_t kUnknown = -32768;
constexpr uint32_t kEarliestEpoch = 1704067200UL;  // 2024-01-01 UTC
constexpr unsigned kMaxPayload = 1024;

enum class Tile : uint8_t {
  Blank, Today, Tomorrow, Sun, Precip, Garage, Trend, Kitchen, Lab, Plants, Wash, Date, Printer
};

enum class PrinterState : uint8_t { None, Idle, Printing, Paused, Error };

struct TileSettings {
  Tile tiles[6];
  char sun[13], precip[13], wash[13];
  int16_t minutes, goal;
  uint16_t printMinutes;  // Zero when no estimate is available.
  PrinterState printer;
  uint8_t hours, step;
  bool enabled, rise, snow, done, fahrenheit;

  // Convert directly to the requested resolution. A quarter C is 450
  // thousandths F. Rounding to quarters first would bias half/whole steps.
  int16_t quarters(long milliF) const {
    const long delta = fahrenheit ? milliF : milliF - 32000L;
    const int increment = enabled ? step : 1;
    const int divisor = (fahrenheit ? 250 : 450) * increment;
    return int16_t((delta + (delta < 0 ? -divisor : divisor) / 2) / divisor * increment);
  }
};

// Owned values survive both the MQTT callback and the JSON document.
// Empty strings and kUnknown represent explicit nulls from Home Assistant.
struct Snapshot {
  uint32_t ts;
  char date[41], time[17], condition[33];
  // Signed quarters in the selected unit (Celsius for the original publisher).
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
  char shortDate[9];       // local month and day for the Date tile
  bool paused;             // retained hold command; only ts is meaningful
  TileSettings ui;
  int16_t garageCentiF;     // unformatted measurement for unit-independent history
};
