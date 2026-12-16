#pragma once

#include <Arduino.h>
#include <r_flash_lp.h>
#include "RefreshHistory.h"

static_assert(FLASH_BASE_ADDRESS + FLASH_TOTAL_SIZE == history::completions + history::blockSize &&
              FLASH_BLOCK_SIZE == history::blockSize, "Expected Uno R4 data flash geometry");

// The dashboard owns the data flash driver for the lifetime of the sketch.
// Use the blocking FSP API so every program, erase and blank check returns
// its own result. No EEPROM block rewrite or background flash interrupt.
class RefreshFlash {
 public:
  bool begin() {
    config.ipl = config.err_ipl = BSP_IRQ_DISABLED;
    config.irq = config.err_irq = FSP_INVALID_VECTOR;
    return R_FLASH_LP_Open(&control, &config) == FSP_SUCCESS;
  }

  bool blank(uint32_t address, uint32_t bytes, bool& empty) {
    flash_result_t result;
    if (R_FLASH_LP_BlankCheck(&control, address, bytes, &result) != FSP_SUCCESS) return false;
    empty = result == FLASH_RESULT_BLANK;
    return empty || result == FLASH_RESULT_NOT_BLANK;
  }

  void read(uint32_t address, void* buffer, uint32_t bytes) {
    auto src = reinterpret_cast<const volatile uint8_t*>(address);
    auto dest = static_cast<uint8_t*>(buffer);
    while (bytes--) *dest++ = *src++;
  }

  bool program(uint32_t address, const void* buffer, uint32_t bytes) {
    return R_FLASH_LP_Write(&control, reinterpret_cast<uint32_t>(buffer), address, bytes)
           == FSP_SUCCESS;
  }

  bool erase(uint32_t address) {
    return R_FLASH_LP_Erase(&control, address, 1) == FSP_SUCCESS;
  }

 private:
  flash_lp_instance_ctrl_t control{};
  flash_cfg_t config{};
};
