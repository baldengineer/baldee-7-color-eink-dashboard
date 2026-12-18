// C++17, ArduinoJson 7. Use the actual ADC conversion result for comparisons.
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <string>
#include "../firmware/HAeInk/NeoOtaPolicy.h"

using namespace neoOta;

static Console::Action command(Console& port, const std::string& bytes) {
  for (char c : bytes) assert(port.read(c) == Console::None);
  const auto result = port.read('\r');
  assert(port.read('\n') == Console::None);
  return result;
}

int main() {
  Console port;
  assert(port.read('r') == Console::Replay);
  assert(command(port, "ota min") == Console::Query);
  assert(command(port, "ota min 3.6") == Console::Set && port.mv == 3600);
  assert(command(port, "ota min 3.751") == Console::Set && port.mv == 3751);
  assert(command(port, "ota min 3.50") == Console::Set && port.mv == 3500);
  assert(command(port, "ota min 4.20") == Console::Set && port.mv == 4200);
  for (auto value : {"", "3", "3.", "3.499", "4.201", "3.6000", "3.5V", " 3.6",
                     "3.6 ", "-3.6", "nan", "inf", "1e1", "default!"})
    assert(command(port, std::string("ota min ") + value) == Console::Invalid);
  assert(command(port, std::string(64, 'x') + "ota min 3.7") == Console::Invalid);
  assert(command(port, std::string("ota min 3.5") + '\0' + "0") == Console::Invalid);
  assert(command(port, "ota min default") == Console::Set && port.mv == 3600);

  assert(enoughPower(false, false, 3.6f, defaultMv));
  assert(!enoughPower(false, false, std::nextafter(3.6f, 0.0f), defaultMv));
  assert(!enoughPower(false, false, 3.6999f, 3700));
  assert(enoughPower(false, false, 3.70f, 3700));
  assert(!enoughPower(false, false, NAN, defaultMv));
  assert(!enoughPower(false, false, 4.6f, defaultMv));
  assert(enoughPower(true, false, NAN, defaultMv));
  assert(!enoughPower(true, true, 3.4f, defaultMv));

  DashboardState panel;
  panel.displayed(5000);
  assert(!panel.due(185000));
  assert(panel.automaticRestMs(184999) == 1);
  panel.toggleView(5500);
  assert(panel.due(35000) && panel.automaticRestMs(35000) == 150000);
  assert(panel.automaticRestMs(185000) == 0);
  panel.displayed(204000);
  panel.restoreAfterUpdate(View::Entries);
  assert(panel.view == View::Entries && !panel.manualPending());
  assert(!panel.due(383999) && panel.due(384000));
  panel.observeBattery(3.4f);
  assert(panel.batteryLow());
  panel.observeBattery(3.49f);
  assert(panel.batteryLow());
  panel.observeBattery(3.50f);
  assert(!panel.batteryLow() && !enoughPower(false, false, 3.5f, defaultMv));

  char label[48];
  tm local{};
  for (int i = 0; i < 1440; ++i) {
    local.tm_hour = i / 60;
    local.tm_min = i % 60;
    assert(footer(label, local));
    assert(strlen(label) <= 31);
    if (!i) assert(!strcmp(label, " (12:00 AM): Update In Progress"));
    if (i == 720) assert(!strcmp(label, " (12:00 PM): Update In Progress"));
    if (i == 907) assert(!strcmp(label, " (3:07 PM): Update In Progress"));
  }

  // The Windows CRT uses US transition rules for a TZ with a DST suffix.
#ifdef _WIN32
  assert(!_putenv_s("TZ", "CST6CDT"));
  _tzset();
#else
  assert(!setenv("TZ", "CST6CDT,M3.2.0/2,M11.1.0/2", 1));
  tzset();
#endif
  auto checkLocal = [&](time_t utc, const char* expected) {
    const auto* time = localtime(&utc);
    assert(time && footer(label, *time) && !strcmp(label, expected));
  };
  checkLocal(1772956800 - 1, " (1:59 AM): Update In Progress");
  checkLocal(1772956800, " (3:00 AM): Update In Progress");
  checkLocal(1793516400 - 1, " (1:59 AM): Update In Progress");
  checkLocal(1793516400, " (1:00 AM): Update In Progress");

  const char* device = "eink-0123456789ab";
  const char* payload = R"({"v":1,"job":"J1-02_9","device":"eink-0123456789ab","board":"um_feathers3neo","build":42,"expires":1800000000})";
  Inbox box;
  box.openedMs = UINT32_MAX - 19;
  assert(box.waiting(99) && !box.waiting(100));
  box.receive(payload, strlen(payload), device);
  assert(box.delivered && !box.waiting(0) && box.changed);
  const Request good = box.request;
  assert(good.valid && !strcmp(good.job, "J1-02_9") && good.build == 42);
  box.changed = false;
  box.receive(payload, strlen(payload), device);
  assert(!box.changed && box.request.sameAs(good));
  assert(!reject(good, 41, good.expires - 1));
  assert(reject(good, 41, good.expires) && reject(good, 42, 1));
  assert(reject(good, 44, 1));
  box.receive(payload, strlen(payload), "eink-0123456789ac");
  assert(!box.request.valid);
  box.receive(nullptr, 0, device);
  assert(!box.request.job[0] && box.changed);
  std::string oversized(385, 'a');
  box.receive(oversized.data(), oversized.size(), device);
  assert(!box.request.valid);
  for (auto malformed : {R"({"job":"../../bad"})", R"({"job":"bad\u0000id"})",
                         R"({"job":123})", "not json", "null", "[]", "{}"}) {
    box.receive(malformed, strlen(malformed), device);
    assert(!box.request.job[0]);
  }
  Record record;
  record.request = good;
  record.phase = Phase::Testing;
  record.slot = 17;
  assert(record.recovery(42, 17, true) == Phase::Confirmed);
  assert(record.recovery(42, 17, false) == Phase::RolledBack);
  assert(record.recovery(41, 16, true) == Phase::RolledBack);
  record.phase = Phase::Starting;
  assert(record.recovery(41, 16, true) == Phase::Failed);
  record.phase = Phase::Failed;
  assert(record.matches(good) && record.terminal());
}
