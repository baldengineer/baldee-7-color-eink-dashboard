// Host test. Compile as C++17 with ArduinoJson 7's src directory on the include path.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "../firmware/HAeInk/DashboardState.h"
#include "../firmware/HAeInk/Decode.h"

static void testAdaptive(JsonDocument data) {
  JsonDocument ui;
  assert(!deserializeJson(ui, R"({
    "t":["tomorrow","precip","trend","wash","plants","lab"],
    "sun":"7:13 AM","rise":true,"p":"6-9 PM","snow":true,"w":"6:40 PM","done":false,
    "m":310,"g":480,"hours":6,"f":false,"step":1,"alt":"climate"
  })"));
  data["ui"] = ui;
  Snapshot s{};
  auto decode = [&] {
    std::string packet;
    serializeJson(data, packet);
    return decodeSnapshot(reinterpret_cast<const uint8_t*>(packet.data()), packet.size(), s);
  };
  // Older publishers still include a secondary screen preference.
  assert(decode() && s.ui.enabled && !s.ui.fahrenheit);
  assert(s.ui.tiles[0] == Tile::Tomorrow && s.ui.tiles[1] == Tile::Precip &&
         s.ui.tiles[2] == Tile::Trend && s.ui.tiles[3] == Tile::Wash &&
         s.ui.tiles[4] == Tile::Plants && s.ui.tiles[5] == Tile::Lab);
  assert(s.ui.minutes == 310 && s.ui.goal == 480 && s.ui.rise && s.ui.snow && !s.ui.done);
  assert(!strcmp(s.ui.precip, "6-9 PM") && !strcmp(s.ui.wash, "6:40 PM"));
  assert(s.garageCentiF == 6500 && s.outdoor == 89);

  JsonObject settings = data["ui"];
  settings["t"][0] = "date";
  data["short_date"] = "Dec 18";
  assert(decode() && s.ui.tiles[0] == Tile::Date && !strcmp(s.shortDate, "Dec 18"));
  settings["t"][0] = "today";
  assert(decode() && s.ui.tiles[0] == Tile::Today);
  for (auto key : {"t", "sun", "p", "w", "m", "rise", "snow", "done", "f",
                   "hours", "step", "g", "alt"}) {
    settings.remove(key);
    assert(!decode());
    settings[key] = ui[key];
  }
  for (auto key : {"sun", "p", "w", "m"}) settings[key] = nullptr;
  assert(decode() && s.ui.minutes == kUnknown && !s.ui.sun[0] &&
         !s.ui.wash[0] && !s.ui.precip[0]);
  settings["m"] = 0;
  assert(decode() && s.ui.minutes == 0);
  settings["m"] = 1500;  // 25-hour day at the end of daylight saving time
  settings["g"] = 1440;
  settings["alt"] = "forecast";
  settings["done"] = true;
  settings["p"] = "Sat 11A-12P";
  assert(decode() && s.ui.done && s.ui.minutes == 1500);

  settings["t"][5] = "printer";
  assert(!decode());  // A selected printer needs either a state or a duration.
  settings["printer"] = 48;
  for (const char* legacy : {"climate", "forecast"}) {
    settings["alt"] = legacy;
    assert(decode() && s.ui.enabled && s.ui.tiles[5] == Tile::Printer && s.ui.printMinutes == 48);
  }
  for (int minutes : {1, 85, 65535}) {
    settings["printer"] = minutes;
    assert(decode() && s.ui.tiles[5] == Tile::Printer &&
           s.ui.printer == PrinterState::Printing && s.ui.printMinutes == minutes);
  }
  settings["printer"] = "printing";
  assert(decode() && s.ui.printer == PrinterState::Printing && !s.ui.printMinutes);
  settings["printer"] = "idle";
  assert(decode() && s.ui.printer == PrinterState::Idle);
  settings["printer"] = "paused";
  assert(decode() && s.ui.printer == PrinterState::Paused);
  settings["printer"] = "error";
  assert(decode() && s.ui.printer == PrinterState::Error);
  settings["t"][5] = "lab";
  settings.remove("printer");
  assert(decode() && s.ui.printer == PrinterState::None && !s.ui.printMinutes);

  for (const char* invalid : {
      R"({"t":["sun"]})", R"({"t":["sun","wash","lab","sun","trend","today","lab"]})",
      R"({"t":["bad","sun","wash","lab","kitchen","today"]})",
      R"({"p":"1234567890123"})", R"({"sun":"8\nAM"})", R"({"w":""})", R"({"m":true})",
      R"({"step":3})", R"({"step":0})", R"({"step":"1"})", R"({"step":257})",
      R"({"hours":0})", R"({"hours":7})", R"({"hours":1.5})",
      R"({"m":-1})", R"({"m":1501})", R"({"g":1441})", R"({"g":null})",
      R"({"rise":null})", R"({"done":1})", R"({"snow":"true"})",
      R"({"printer":null})", R"({"printer":true})", R"({"printer":"unknown"})",
      R"({"printer":"85"})", R"({"printer":1.5})", R"({"printer":0})",
      R"({"printer":-1})", R"({"printer":65536})",
      R"({"alt":"unknown"})", R"({"f":"false"})"}) {
    JsonDocument bad;
    assert(!deserializeJson(bad, invalid));
    for (JsonPairConst entry : bad.as<JsonObjectConst>()) {
      const char* key = entry.key().c_str();
      settings[key] = entry.value();
      assert(!decode());
      if (ui[key].isUnbound()) settings.remove(key);
      else settings[key] = ui[key];
    }
  }

  // Round only once, including negative ties and non-integral Fahrenheit.
  settings["step"] = 2;
  data["weather"]["temp_f"] = 32.449;
  data["rooms"]["garage"][0] = 31.55;
  assert(decode() && s.outdoor == 0 && s.rooms[2][0] == -2 && s.garageCentiF == 3155);
  settings["step"] = 4;
  data["weather"]["temp_f"] = 32.899;
  assert(decode() && s.outdoor == 0 && s.rooms[2][0] == 0);
  settings["f"] = true;
  data["weather"]["temp_f"] = -0.5;
  assert(decode() && s.outdoor == -4 && s.rooms[2][0] == 128 && s.forecast[0][0] == 324);
  settings["step"] = 1;
  data["weather"]["temp_f"] = 71.125;
  data["rooms"]["garage"][0] = nullptr;
  assert(decode() && s.outdoor == 285 && s.garageCentiF == kUnknown);

  // Exercise maximum strings, the independent payload limit, and a downgrade.
  for (const char* k : {"sun", "p", "w"}) settings[k] = std::string(12, 'x');
  for (int i = 0; i < 6; ++i) settings["t"][i] = "tomorrow";
  settings["printer"] = "printing";
  data["footer"] = std::string(47, 'x');
  data["date"] = std::string(40, 'x');
  data["time"] = std::string(16, 'x');
  data["weather"]["condition"] = std::string(32, 'x');
  data["short_date"] = "Sep 30";
  data["week"] = ".......";
  data["weekday"] = 3;
  assert(decode());
  std::string packet;
  serializeJson(data, packet);
  assert(packet.size() < kMaxPayload);
  packet.resize(kMaxPayload + 1, ' ');
  const auto* bytes = reinterpret_cast<const uint8_t*>(packet.data());
  assert(decodeSnapshot(bytes, kMaxPayload, s));
  assert(!decodeSnapshot(bytes, kMaxPayload + 1, s));
  data["ui"] = nullptr;
  assert(!decode());
  data.remove("ui");
  assert(decode() && !s.ui.enabled && !s.ui.fahrenheit);
}

static void testGarageHistory() {
  DashboardState state;
  Snapshot s{};
  s.ts = 1800000000;
  s.garageCentiF = 3700;
  auto& h = state.garage.centiF;
  assert(state.accept(s, s.ts, 0) == Verdict::Fresh);
  assert(h[24] == 3700 && h[23] == kUnknown);
  s.garageCentiF = 3625;
  assert(state.accept(s, s.ts, 0) == Verdict::Duplicate && h[24] == 3700);
  s.ts += 300;
  assert(state.accept(s, s.ts, 0) == Verdict::Fresh && h[24] == 3625 && h[23] == kUnknown);
  s.ts += 1500;
  s.garageCentiF = 3410;
  assert(state.accept(s, s.ts, 0) == Verdict::Fresh);
  assert(h[22] == 3625 && h[23] == kUnknown && h[24] == 3410);
  s.ts += 900;
  s.garageCentiF = kUnknown;
  assert(state.accept(s, s.ts + kStaleSeconds, 0) == Verdict::Stale && h[24] == 3410);
  assert(state.accept(s, s.ts, 0) == Verdict::Fresh && h[23] == 3410 && h[24] == kUnknown);
  s.ts += 900;
  s.paused = true;
  assert(state.accept(s, s.ts, 0) == Verdict::Fresh && h[23] == 3410);
  s.ts += 7 * 3600;
  s.paused = false;
  s.garageCentiF = 3300;
  assert(state.accept(s, s.ts, 0) == Verdict::Fresh && h[24] == 3300);
  for (int i = 0; i < 24; ++i) assert(h[i] == kUnknown);
}

static void testHold(Snapshot home) {
  Snapshot hold = home;
  auto decode = [&](const char* text) {
    return decodeSnapshot(reinterpret_cast<const uint8_t*>(text), strlen(text), hold);
  };
  for (const char* invalid : {
      R"({"v":1,"ts":1800000000,"paused":false})",
      R"({"v":1,"ts":1800000000,"paused":"true"})",
      R"({"v":1,"ts":1800000000,"paused":1})",
      R"({"v":1,"ts":1800000000,"paused":null})",
      R"({"v":1,"ts":1800000000,"paused":true,"date":"Monday"})",
      R"({"v":1,"ts":0,"paused":true})",
      R"({"v":1,"paused":true})",
      R"({"v":2,"ts":1800000000,"paused":true})"}) {
    assert(!decode(invalid));
  }
  assert(decode(R"({"v":1,"ts":1800000000,"paused":true})"));
  assert(hold.paused && hold.ts == home.ts && !hold.date[0]);

  DashboardState panel;
  assert(panel.accept(hold, 0, 0) == Verdict::Unverified);
  assert(panel.accept(hold, hold.ts - 61, 0) == Verdict::Future);
  assert(!panel.paused());
  assert(panel.accept(home, home.ts, 0) == Verdict::Fresh);
  panel.displayed(1000);
  assert(panel.requestRefresh(2000) && panel.manualPending());
  assert(panel.accept(hold, hold.ts, 3000) == Verdict::Fresh);
  assert(panel.accept(hold, hold.ts, 4000) == Verdict::Duplicate);
  assert(!panel.requestRefresh(5000));
  assert(panel.paused() && !panel.manualPending());
  assert(panel.accept(home, home.ts, 6000) == Verdict::Fresh);
  assert(!panel.paused() && panel.nextEventMs(6000) == kGuardMs - 5000);
  assert(panel.due(kGuardMs + 1000));

  // Reboot mid-trip with only an old retained hold. No waiting, stale or daily frame.
  DashboardState boot;
  const uint32_t now = hold.ts + 86400;
  assert(boot.accept(hold, now, 0) == Verdict::Fresh);
  boot.tick(2 * kDayMs);
  assert(boot.mode == Screen::Fresh && !boot.due(2 * kDayMs));
  assert(boot.nextEventMs(2 * kDayMs) == UINT32_MAX);
  --home.ts;
  assert(boot.accept(home, now, 2 * kDayMs) == Verdict::Older);
  home.ts = now - kStaleSeconds;
  assert(boot.accept(home, now, 2 * kDayMs) == Verdict::Stale);
  assert(boot.paused() && boot.sample.ts == hold.ts);

  // Show the protective icon once. Recovery waits for fresh home data.
  boot.observeBattery(3.3f);
  assert(boot.due(2 * kDayMs));
  boot.displayed(2 * kDayMs);
  boot.observeBattery(3.6f);
  assert(boot.nextEventMs(2 * kDayMs) == UINT32_MAX);
  home.ts = now;
  assert(boot.accept(home, now, 2 * kDayMs) == Verdict::Fresh);
  assert(!boot.paused() && boot.nextEventMs(2 * kDayMs) == kGuardMs);
  assert(boot.accept(hold, now, 2 * kDayMs) == Verdict::Older);
  assert(boot.due(2 * kDayMs + kGuardMs));
}

int main() {
  JsonDocument data;
  assert(!deserializeJson(data, R"({
    "v":1,"ts":1800000000,"date":"Friday, January 15","time":"2:00 AM",
    "weather":{"condition":"sunny","temp_f":72,"today":[81,31],"tomorrow":[32,-40]},
    "rooms":{"kitchen":[70,45],"lab":[69,40],"garage":[65,52]},
    "doors":{"front":"closed","side":"open","back":"open","fridge":"closed"},
    "locks":{"front":"locked","side":"unlocked","back":"locked"},
    "lights":{"plants":"on","i_love_lamp":"off"}
  })"));
  Snapshot sample{};
  auto decode = [&] {
    std::string payload;
    serializeJson(data, payload);
    return decodeSnapshot(reinterpret_cast<const uint8_t*>(payload.data()), payload.size(), sample);
  };
  auto unknown = [&] {
    assert(!sample.doors[2][0] && !sample.doors[3][0]);
    assert(!sample.lights[0][0] && !sample.lights[1][0]);
    assert(!strcmp(sample.locks[2], "locked"));
  };

  sample.paused = true;
  assert(decode() && !sample.paused);
  testHold(sample);
  testAdaptive(data);
  testGarageHistory();
  // Old integer F readings still work. Conversion rounds only at the
  // quarter-degree C step, and room humidity stays in whole percent.
  assert(sample.outdoor == 89 && sample.rooms[2][0] == 73 && sample.rooms[2][1] == 52);
  assert(sample.forecast[0][0] == 109 && sample.forecast[0][1] == -2);
  assert(sample.forecast[1][0] == 0 && sample.forecast[1][1] == -160);
  data["weather"]["temp_f"] = 31.775;  // exactly -0.125 C
  data["rooms"]["garage"][0] = 69.875;
  assert(decode() && sample.outdoor == -1 && sample.rooms[2][0] == 84);
  data["weather"]["temp_f"] = nullptr;
  data["rooms"]["garage"][0] = nullptr;
  assert(decode() && sample.outdoor == kUnknown && sample.rooms[2][0] == kUnknown);
  data["rooms"]["garage"][0] = 65;
  for (double f : {-160.001, 160.001}) {
    data["weather"]["temp_f"] = f;
    assert(!decode());
  }
  // Test either side of each rounding boundary and the carry to 1 degree.
  for (int sign : {-1, 1}) {
    for (int q = 0; q < 4; ++q) {
      const int midpoint = 225 + q * 450;
      for (int offset : {-1, 0, 1}) {
        data["weather"]["temp_f"] = 32 + sign * (midpoint + offset) / 1000.0;
        assert(decode() && sample.outdoor == sign * (q + (offset >= 0)));
      }
    }
  }
  data["weather"]["temp_f"] = 72;
  assert(decode());
  assert(!strcmp(sample.doors[2], "open") && !strcmp(sample.doors[3], "closed"));
  assert(!strcmp(sample.lights[0], "on") && !strcmp(sample.lights[1], "off"));
  assert(!sample.garageLit);
  assert(!sample.footer[0]);
  assert(!sample.week[0] && !sample.shortDate[0]);

  data["week"] = "T..B.R.";
  assert(!decode());
  data["weekday"] = 0;
  data["short_date"] = "Jan 15";
  assert(decode() && !strcmp(sample.week, "T..B.R.") && sample.weekday == 0);
  assert(!strcmp(sample.shortDate, "Jan 15"));
  data["weekday"] = 6;
  data["week"] = "......X";  // Future markers must not invalidate the whole snapshot.
  assert(decode() && sample.weekday == 6);
  for (int invalid : {-1, 7, 256}) {
    data["weekday"] = invalid;
    assert(!decode());
  }
  data["weekday"] = "1";
  assert(!decode());
  data["weekday"] = 1;
  for (const char* invalid : {"", "......", "........", "...\n...", "Monday\t"}) {
    data["week"] = invalid;
    assert(!decode());
  }
  data.remove("week");
  assert(!decode());
  data.remove("weekday");
  assert(decode() && !sample.week[0] && !strcmp(sample.shortDate, "Jan 15"));
  data.remove("short_date");
  assert(decode() && !sample.week[0] && !sample.shortDate[0]);

  data["pickup"] = "Recycling today / Trash tomorrow";
  assert(decode() && !sample.footer[0]);
  data["footer"] = "Rain expected after 5 PM";
  assert(decode() && !strcmp(sample.footer, "Rain expected after 5 PM"));
  data["footer"] = nullptr;
  assert(decode() && !sample.footer[0]);
  data["footer"] = "";
  assert(decode() && !sample.footer[0]);
  data["footer"] = 1;
  assert(!decode());
  data["footer"] = "Rain\ntoday";
  assert(!decode());
  data["footer"] = std::string(48, 'x');
  assert(!decode());
  data["footer"] = std::string(47, 'x');
  assert(decode() && strlen(sample.footer) == 47);
  data.remove("footer");
  assert(decode() && !sample.footer[0]);
  data.remove("pickup");

  data["garage_lit"] = true;
  assert(decode() && sample.garageLit);
  data["garage_lit"] = nullptr;
  assert(decode() && !sample.garageLit);
  data["garage_lit"] = false;
  assert(decode() && !sample.garageLit);
  data["garage_lit"] = "true";
  assert(!decode());
  data["garage_lit"] = 1;
  assert(!decode());
  data["garage_lit"] = true;
  assert(decode() && sample.garageLit);
  data.remove("garage_lit");
  assert(decode() && !sample.garageLit);

  // A retained snapshot from the original publisher must clear previous readings.
  data["doors"].remove("back");
  data["doors"].remove("fridge");
  data.remove("lights");
  assert(decode());
  unknown();

  data["doors"]["back"] = "closed";
  assert(!decode());
  data["doors"]["fridge"] = "open";
  assert(!decode());
  data["lights"]["plants"] = "off";
  assert(!decode());
  data["lights"]["i_love_lamp"] = "on";
  assert(decode());
  assert(!strcmp(sample.doors[2], "closed") && !strcmp(sample.doors[3], "open"));
  assert(!strcmp(sample.lights[0], "off") && !strcmp(sample.lights[1], "on"));

  data["doors"]["back"] = nullptr;
  data["doors"]["fridge"] = nullptr;
  data["lights"]["plants"] = nullptr;
  data["lights"]["i_love_lamp"] = nullptr;
  assert(decode());
  unknown();

  data["doors"]["back"] = "locked";
  assert(!decode());
  data["doors"]["back"] = nullptr;
  data["doors"]["fridge"] = "on";
  assert(!decode());
  data["doors"]["fridge"] = nullptr;
  data["lights"]["plants"] = "bad";
  assert(!decode());
  data["lights"]["plants"] = nullptr;
  data["lights"]["i_love_lamp"] = false;
  assert(!decode());
  std::puts("Snapshot hold, legacy fields, adaptive tiles, temperatures and garage history passed.");
}
