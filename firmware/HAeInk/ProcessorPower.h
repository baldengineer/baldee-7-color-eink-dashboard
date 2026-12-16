#pragma once

#include <stdint.h>
#ifdef ARDUINO
#include <Arduino.h>
#include <r_lpm.h>
#endif

// Uno R4 WiFi, Renesas UNO 1.6.0. In Sleep, AGT0 still gets PCLKB / 8
// and advances millis() every 1 ms. Software Standby would stop this
// clock and the matrix timer. The board's LOCO-based RTC is too imprecise
// for the refresh history's 2% drift allowance.
class ProcessorPower {
 public:
  bool begin() {
    config.low_power_mode = LPM_MODE_SLEEP;
    ready = R_LPM_Open(&control, &config) == FSP_SUCCESS;
    return ready;
  }

  bool available() const { return ready; }

  // Call from the main loop with interrupts enabled. A serial or matrix
  // interrupt may wake WFI before the next tick. Only count elapsed time.
  void sleepFor(uint32_t ms) {
    const uint32_t start = millis();
    uint32_t elapsed = 0;
    while (elapsed < ms) {
      if (!ready) {
        delay(ms - elapsed);  // comparison build or failed LPM driver
        return;
      }
      if (R_LPM_LowPowerModeEnter(&control) != FSP_SUCCESS) ready = false;
      elapsed = millis() - start;
    }
  }

 private:
  lpm_cfg_t config{};  // R_LPM_Open retains this pointer
  lpm_instance_ctrl_t control{};
  bool ready = false;
};
