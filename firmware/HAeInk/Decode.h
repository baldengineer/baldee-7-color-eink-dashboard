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

inline bool reading(JsonVariantConst value, int16_t& out, bool humidity = false) {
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
    // One quarter of a degree C is 0.450 F. Use the publisher's thousandths
    // so binary float error at a midpoint cannot change which way we round.
    const long delta = lroundf(n * 1000) - 32000;
    out = int16_t((delta + (delta < 0 ? -225 : 225)) / 450);
  }
  return true;
}

inline bool pair(JsonVariantConst values, int16_t (&out)[2], bool room = false) {
  return values.is<JsonArrayConst>() && values.size() == 2 &&
         reading(values[0], out[0]) && reading(values[1], out[1], room);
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
  out.week[0] = out.shortDate[0] = 0;
  out.weekday = 0;
  if (!week.isNull() || !weekday.isNull()) {
    if (!readText(week, out.week, false) || strlen(out.week) != 7 ||
        !weekday.is<uint8_t>() || weekday.as<uint8_t>() > 6) return false;
    out.weekday = weekday.as<uint8_t>();
    if (!data["short_date"].isNull() && !readText(data["short_date"], out.shortDate)) return false;
  }
  return readText(data["date"], out.date, false) && readText(data["time"], out.time, false) &&
         readText(weather["condition"], out.condition) && reading(weather["temp_f"], out.outdoor) &&
         pair(weather["today"], out.forecast[0]) && pair(weather["tomorrow"], out.forecast[1]) &&
         pair(rooms["kitchen"], out.rooms[0], true) && pair(rooms["lab"], out.rooms[1], true) &&
         pair(rooms["garage"], out.rooms[2], true) &&
         door(doors["front"], out.doors[0]) && door(doors["side"], out.doors[1]) &&
         extraStates(doors, data["lights"], out) &&
         lock(locks["front"], out.locks[0]) && lock(locks["side"], out.locks[1]) &&
         lock(locks["back"], out.locks[2]);
}
