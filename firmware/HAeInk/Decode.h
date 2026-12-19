#pragma once

#include <ArduinoJson.h>
#include <math.h>
#include "Snapshot.h"

namespace snapshot_json {

// An explicit null is an unavailable reading. A missing key is a schema error.
inline bool unavailable(JsonVariantConst value) {
  return !value.isUnbound() && value.isNull();
}

template <size_t N>
bool readText(JsonVariantConst value, char (&out)[N], bool nullable = true) {
  if (nullable && unavailable(value)) {
    out[0] = 0;
    return true;
  }
  const JsonString text = value.as<JsonString>();
  if (!text.size() || text.size() >= N) return false;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text.c_str()[i];
    if (c < ' ' || c > '~') return false;
    out[i] = c;
  }
  out[text.size()] = 0;
  return true;
}

// A positive minute count implies an active print. A job without a usable
// estimate sends "printing" until OctoPrint can predict a finish time.
inline bool readPrinter(JsonVariantConst value, TileSettings& out) {
  if (value.isUnbound()) {
    for (Tile tile : out.tiles)
      if (tile == Tile::Printer) return false;
    return true;
  }
  if (value.is<uint16_t>()) {
    out.printer = PrinterState::Printing;
    out.printMinutes = value;
    return out.printMinutes > 0;
  }
  if (value == "idle") out.printer = PrinterState::Idle;
  else if (value == "printing") out.printer = PrinterState::Printing;
  else if (value == "paused") out.printer = PrinterState::Paused;
  else if (value == "error") out.printer = PrinterState::Error;
  else return false;
  return true;
}

inline bool readSettings(JsonVariantConst ui, TileSettings& out) {
  out = TileSettings{};
  if (ui.isUnbound()) return true;
  const auto tiles = ui["t"];
  if (!tiles.is<JsonArrayConst>() || tiles.size() != 6) return false;
  static const struct { const char* code; Tile tile; } supported[] = {
    {"today", Tile::Today}, {"tomorrow", Tile::Tomorrow}, {"sun", Tile::Sun},
    {"precip", Tile::Precip}, {"garage", Tile::Garage}, {"trend", Tile::Trend},
    {"kitchen", Tile::Kitchen}, {"lab", Tile::Lab}, {"plants", Tile::Plants},
    {"wash", Tile::Wash}, {"blank", Tile::Blank}, {"date", Tile::Date},
    {"printer", Tile::Printer}
  };
  for (int i = 0; i < 6; ++i) {
    char code[9];
    if (!readText(tiles[i], code, false)) return false;
    bool found = false;
    for (const auto& option : supported) {
      if (strcmp(code, option.code)) continue;
      out.tiles[i] = option.tile;
      found = true;
      break;
    }
    if (!found) return false;
  }
  if (!readPrinter(ui["printer"], out)) return false;
  // Older snapshots can still request climate. Both values now open Forecast.
  char alternate[9];
  if (!readText(ui["sun"], out.sun) || !readText(ui["p"], out.precip) ||
      !readText(ui["w"], out.wash) || !readText(ui["alt"], alternate, false) ||
      (strcmp(alternate, "climate") && strcmp(alternate, "forecast")) ||
      !ui["rise"].is<bool>() || !ui["snow"].is<bool>() ||
      !ui["done"].is<bool>() || !ui["f"].is<bool>()) return false;
  const auto minutes = ui["m"];
  if ((!unavailable(minutes) && (!minutes.is<uint16_t>() || minutes > 1500)) ||
      !ui["g"].is<uint16_t>() || ui["g"] > 1440 ||
      !ui["hours"].is<uint8_t>() || ui["hours"] < 1 || ui["hours"] > 6 ||
      !ui["step"].is<uint8_t>() || (ui["step"] != 1 && ui["step"] != 2 && ui["step"] != 4))
    return false;
  out.rise = ui["rise"];
  out.snow = ui["snow"];
  out.done = ui["done"];
  out.fahrenheit = ui["f"];
  out.minutes = minutes | kUnknown;
  out.goal = ui["g"];
  out.hours = ui["hours"];
  out.step = ui["step"];
  out.enabled = true;
  return true;
}

inline bool reading(JsonVariantConst value, int16_t& out, const TileSettings& ui,
                    bool humidity = false) {
  if (unavailable(value)) {
    out = kUnknown;
    return true;
  }
  if (!value.is<float>()) return false;
  const float n = value.as<float>();
  if (!(n >= (humidity ? 0 : -160) && n <= (humidity ? 100 : 160))) return false;
  if (humidity) {
    out = int16_t(roundf(n));
  } else {
    out = ui.quarters(lroundf(n * 1000));
  }
  return true;
}

inline bool pair(JsonVariantConst values, int16_t (&out)[2], const TileSettings& ui,
                 bool room = false) {
  return values.is<JsonArrayConst>() && values.size() == 2 &&
         reading(values[0], out[0], ui) && reading(values[1], out[1], ui, room);
}

inline bool door(JsonVariantConst state, char (&out)[7]) {
  return readText(state, out) && (!out[0] || state == "closed" || state == "open");
}

inline bool light(JsonVariantConst state, char (&out)[4]) {
  return readText(state, out) && (!out[0] || state == "on" || state == "off");
}

inline bool extraStates(JsonVariantConst doors, JsonVariantConst lights, Snapshot& out) {
  // The broker can still hold an original v1 snapshot during an upgrade.
  if (doors["back"].isUnbound() && doors["fridge"].isUnbound() && lights.isUnbound()) {
    out.doors[2][0] = out.doors[3][0] = out.lights[0][0] = out.lights[1][0] = 0;
    return true;
  }
  return door(doors["back"], out.doors[2]) && door(doors["fridge"], out.doors[3]) &&
         light(lights["plants"], out.lights[0]) && light(lights["i_love_lamp"], out.lights[1]);
}

inline bool lock(JsonVariantConst state, char (&out)[10]) {
  return readText(state, out) && (!out[0] || state == "locked" || state == "unlocked" ||
         state == "locking" || state == "unlocking" || state == "jammed" ||
         state == "open" || state == "opening");
}

// ArduinoJson stops at the closing brace. Reject any non-whitespace suffix.
struct Reader {
  const uint8_t* cursor;
  const uint8_t* end;
  int read() { return cursor < end ? *cursor++ : -1; }
};

}  // namespace snapshot_json

inline bool decodeSnapshot(const uint8_t* payload, size_t length, Snapshot& out) {
  using namespace snapshot_json;
  if (!length || length > kMaxPayload) return false;
  Reader reader{payload, payload + length};
  JsonDocument doc;
  if (deserializeJson(doc, reader, DeserializationOption::NestingLimit(5))) return false;
  while (reader.cursor < reader.end) {
    const int c = reader.read();
    if (c != ' ' && c != '\t' && c != '\n' && c != '\r') return false;
  }

  const JsonVariantConst data = doc.as<JsonVariantConst>();
  const auto weather = data["weather"];
  const auto rooms = data["rooms"];
  const auto doors = data["doors"];
  const auto locks = data["locks"];
  if (!data["v"].is<int>() || data["v"] != 1 || !data["ts"].is<uint32_t>()) return false;
  const uint32_t ts = data["ts"].as<uint32_t>();
  if (ts < kEarliestEpoch) return false;
  const auto paused = data["paused"];
  if (!paused.isUnbound()) {
    // A hold is a separate, compact message. Only a complete snapshot
    // without this key can release it.
    if (data.size() != 3 || !paused.is<bool>() || !paused.as<bool>()) return false;
    out = Snapshot{};
    out.ts = ts;
    out.paused = true;
    return true;
  }
  out.ts = ts;
  out.paused = false;
  if (!readSettings(data["ui"], out.ui) ||
      !pair(rooms["garage"], out.rooms[2], out.ui, true)) return false;
  out.garageCentiF = out.rooms[2][0] == kUnknown ? kUnknown :
                     int16_t(lroundf(rooms["garage"][0].as<float>() * 100));
  // Older v1 publishers omit the field. Both missing and null hide the bulb.
  const auto lit = data["garage_lit"];
  if (!lit.isNull() && !lit.is<bool>()) return false;
  out.garageLit = lit | false;
  // Ignore the old pickup text, including in retained pre-upgrade snapshots.
  const auto footer = data["footer"];
  out.footer[0] = 0;
  if (!footer.isNull() && footer != "" && !readText(footer, out.footer)) return false;
  // A retained v1 snapshot without a week still has the full date.
  // Future event codes fall back to the weekday initial on older firmware.
  const auto week = data["week"];
  const auto weekday = data["weekday"];
  out.shortDate[0] = 0;
  if (!data["short_date"].isNull() && !readText(data["short_date"], out.shortDate)) return false;
  out.week[0] = 0;
  out.weekday = 0;
  if (!week.isNull() || !weekday.isNull()) {
    if (!readText(week, out.week, false) || strlen(out.week) != 7 ||
        !weekday.is<uint8_t>() || weekday.as<uint8_t>() > 6) return false;
    out.weekday = weekday.as<uint8_t>();
  }
  return readText(data["date"], out.date, false) && readText(data["time"], out.time, false) &&
         readText(weather["condition"], out.condition) && reading(weather["temp_f"], out.outdoor, out.ui) &&
         pair(weather["today"], out.forecast[0], out.ui) &&
         pair(weather["tomorrow"], out.forecast[1], out.ui) &&
         pair(rooms["kitchen"], out.rooms[0], out.ui, true) &&
         pair(rooms["lab"], out.rooms[1], out.ui, true) &&
         door(doors["front"], out.doors[0]) && door(doors["side"], out.doors[1]) &&
         extraStates(doors, data["lights"], out) &&
         lock(locks["front"], out.locks[0]) && lock(locks["side"], out.locks[1]) &&
         lock(locks["back"], out.locks[2]);
}
