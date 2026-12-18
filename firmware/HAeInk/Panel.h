#pragma once

#include <GxEPD2_7C.h>
#include "Dashboard.h"

#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
constexpr uint16_t kPageRows = 8;  // 2,400 bytes, leave room for BearSSL
#else
constexpr uint16_t kPageRows = 16;
#endif
constexpr uint32_t kSetupTimeoutMs = 5000;
constexpr uint32_t kRefreshTimeoutMs = 45000;

// GxEPD2 logs timeouts but nextPage() doesn't return an error. Collect
// timings at the driver boundary, before the automatic power-off.
class DashboardPanel : public GxEPD2_565c {
 public:
  DashboardPanel() : GxEPD2_565c(kCS, kDC, kReset, kBusy) {
    _busy_timeout = kSetupTimeoutMs * 1000UL;  // GxEPD2 uses microseconds
  }

  using GxEPD2_565c::refresh;
  void refresh(bool partial = false) override {
    _busy_timeout = kRefreshTimeoutMs * 1000UL;
    const uint32_t start = millis();
    GxEPD2_565c::refresh(partial);
    refreshMs = millis() - start;
    _busy_timeout = kSetupTimeoutMs * 1000UL;
    // A full ACeP refresh takes seconds. A near-instant return can mean
    // the BUSY wire is open or tied high.
    refreshOK = refreshMs >= 1000 && refreshMs < kRefreshTimeoutMs &&
                digitalRead(kBusy) == HIGH;
  }

  void powerOff() override {
    // Waveshare epd5in65f waits for HIGH after refresh, LOW after 0x02.
    // Use the library's bounded wait with inverted polarity just for 0x02.
    const bool wasHigh = digitalRead(kBusy) == HIGH;
    _busy_level = HIGH;
    const uint32_t start = millis();
    GxEPD2_565c::powerOff();
    powerOffMs = millis() - start;
    powerOffOK = wasHigh && powerOffMs < kSetupTimeoutMs &&
                 digitalRead(kBusy) == LOW;
    _busy_level = LOW;
  }

  uint32_t refreshMs = 0, powerOffMs = 0;
  bool refreshOK = false, powerOffOK = false;
};

GxEPD2_7C<DashboardPanel, kPageRows> display{DashboardPanel()};
constexpr uint16_t kWidth = DashboardPanel::WIDTH, kHeight = DashboardPanel::HEIGHT;
static_assert(kWidth == 600 && kHeight == 448 && kHeight % kPageRows == 0,
              "The layout requires a 600 x 448 panel with whole pages");

void reportTiming(const char* phase, uint32_t elapsed, bool ok) {
  Serial.print(phase);
  Serial.print(elapsed);
  Serial.println(ok ? " ms OK" : " ms FAULT");
}

bool showFrame(const Snapshot& sample, Screen mode, View view, const FrameClimate& climate,
               float batteryVoltage, bool batteryLow, const char* updateFooter = nullptr) {
  static bool initialized = false;
  if (!initialized) {
    display.init(115200, true, 2, false, SPI, SPISettings(2000000, MSBFIRST, SPI_MODE0));
    display.setFullWindow();
    display.setTextWrap(false);
    initialized = true;
  }
  const uint32_t start = millis();
  display.firstPage();  // wakes a hibernating panel and starts a new write
  const uint32_t setupMs = millis() - start;
  const bool ready = setupMs < kSetupTimeoutMs && digitalRead(kBusy) == HIGH;
  reportTiming("Init + power on: ", setupMs, ready);

  uint16_t pages = 0;
  if (ready) {
    do {
      if (batteryLow) drawEmptyBattery(display);
      else drawDashboard(display, sample, mode, view, climate, batteryVoltage, updateFooter);
      ++pages;
    } while (display.nextPage());  // one refresh, then powerOff()
    Serial.print("Pages sent: ");
    Serial.println(pages);
    reportTiming("Refresh: ", display.epd2.refreshMs, display.epd2.refreshOK);
  } else {
    display.powerOff();
  }
  reportTiming("Power off: ", display.epd2.powerOffMs, display.epd2.powerOffOK);
  delay(300);
  display.hibernate();
#if defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
  digitalWrite(kDC, LOW);  // don't source current into GPIO15's boot pulldown
#endif
  delay(100);
  Serial.println("Sleep command sent.");
  return ready && pages == kHeight / kPageRows &&
         display.epd2.refreshOK && display.epd2.powerOffOK;
}
