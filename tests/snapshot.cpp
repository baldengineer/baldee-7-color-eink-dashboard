// Host test. Compile as C++17 with ArduinoJson 7's src directory on the include path.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "../firmware/HAeInk/DashboardState.h"
#include "../firmware/HAeInk/Decode.h"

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
  assert(panel.toggleView(2000) && panel.requestRefresh(2000));
  assert(panel.accept(hold, hold.ts, 3000) == Verdict::Fresh);
  assert(panel.accept(hold, hold.ts, 4000) == Verdict::Duplicate);
  assert(!panel.toggleView(5000) && !panel.requestRefresh(5000));
  assert(panel.paused() && !panel.manualPending() && panel.view == View::Dashboard);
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
  std::puts("Snapshot hold, temperature, door, light, weekday and footer tests passed.");
}
