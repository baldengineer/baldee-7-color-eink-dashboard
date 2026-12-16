// C++17 host test. Model AGT0 ticks interleaved with unrelated interrupts.
#include <cassert>
#include <cstdint>
#include <cstdio>

enum { FSP_SUCCESS, FSP_ERROR };
enum { LPM_MODE_SLEEP = 1 };
struct lpm_cfg_t { int low_power_mode; };
struct lpm_instance_ctrl_t { const lpm_cfg_t* config; };

uint32_t now, delayed, entries, failAt;
bool failOpen;
uint32_t millis() { return now; }
void delay(uint32_t ms) {
  delayed += ms;
  now += ms;
}

int R_LPM_Open(lpm_instance_ctrl_t* control, const lpm_cfg_t* config) {
  control->config = config;
  return failOpen ? FSP_ERROR : FSP_SUCCESS;
}

int R_LPM_LowPowerModeEnter(lpm_instance_ctrl_t* control) {
  assert(control->config->low_power_mode == LPM_MODE_SLEEP);
  if (++entries == failAt) return FSP_ERROR;
  if (entries % 2 == 0) ++now;
  return FSP_SUCCESS;
}

#include "../firmware/HAeInk/ProcessorPower.h"

int main() {
  ProcessorPower cpu;
  cpu.sleepFor(20);  // begin omitted for always-awake comparison
  assert(!entries && delayed == 20 && now == 20);
  failOpen = true;
  assert(!cpu.begin() && !cpu.available());
  cpu.sleepFor(10);
  assert(!entries && delayed == 30 && now == 30);

  failOpen = false;
  assert(cpu.begin() && cpu.available());
  now = UINT32_MAX - 19;
  delayed = 0;
  cpu.sleepFor(0);
  assert(!entries);
  cpu.sleepFor(40);
  assert(entries == 80 && now == 20 && !delayed);

  failAt = entries + 5;  // error after two ticks, wait only the remainder
  cpu.sleepFor(10);
  assert(!cpu.available() && entries == failAt && now == 30 && delayed == 8);
  cpu.sleepFor(1);
  assert(entries == failAt && now == 31 && delayed == 9);
  puts("Processor power tests passed");
}
