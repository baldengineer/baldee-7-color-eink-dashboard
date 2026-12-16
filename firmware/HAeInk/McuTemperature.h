#pragma once

#include <Arduino.h>
#include <analog.h>

// RA4M1 hardware manual §§35.3.2.3, 37.3.1. The dashboard is the sole
// ADC user. Keep AVCC as the ADC reference and scan the two internal
// inputs separately. Their ratio cancels variation in USB supply voltage.
inline bool readMcuTemperature(float& celsius) {
  const uint16_t cal125 = (uint16_t(R_TSN->TSCDRH) << 8) | R_TSN->TSCDRL;
  if (!cal125 || cal125 >= 4095) return false;

  ADC_Container adc(0, nullptr);  // Uno core defaults to 14-bit single scan
  adc.ctrl = {};
  if (R_ADC_Open(&adc.ctrl, &adc.cfg) != FSP_SUCCESS) return false;

  auto sample = [&](uint32_t mask, adc_channel_t channel, uint32_t& sum) {
    adc.channel_cfg.scan_mask = mask;
    // FSP programs the 5 us minimum sample time for each internal channel.
    if (R_ADC_ScanCfg(&adc.ctrl, &adc.channel_cfg) != FSP_SUCCESS) return false;
    delayMicroseconds(10);  // allow the sensor to start
    const uint32_t start = micros();
    for (int i = 0; i < 8; ++i) {
      if (R_ADC_ScanStart(&adc.ctrl) != FSP_SUCCESS) return false;
      adc_status_t status{};
      do {
        if (micros() - start >= 1000 ||
            R_ADC_StatusGet(&adc.ctrl, &status) != FSP_SUCCESS) return false;
      } while (status.state != ADC_STATE_IDLE);
      uint16_t raw = 0;
      if (R_ADC_Read(&adc.ctrl, channel, &raw) != FSP_SUCCESS ||
          !raw || raw >= 16383) return false;
      sum += raw;
    }
    return true;
  };

  uint32_t sensor = 0, reference = 0;
  const bool ok = sample(ADC_MASK_TEMPERATURE, ADC_CHANNEL_TEMPERATURE, sensor) &&
                  sample(ADC_MASK_VOLT, ADC_CHANNEL_VOLT, reference);
  if (!ok) R_ADC_ScanStop(&adc.ctrl);
  adc.ctrl.p_reg->ADEXICR = 0;  // deselect internal inputs before module stop
  if (R_ADC_Close(&adc.ctrl) != FSP_SUCCESS || !ok) return false;

  // Factory calibration is a 12-bit reading at 3.3 V and 125 °C.
  // The nominal 1.43 V bandgap and typical slope limit absolute accuracy.
  const float volts = AR_INTERNAL_VOLTAGE * sensor / reference;
  const float volts125 = 3.3f * cal125 / 4096.0f;
  const float slope = BSP_FEATURE_ADC_TSN_SLOPE * 1e-6f;  // V per °C
  const float result = 125.0f + (volts - volts125) / slope;
  if (result < -40.0f || result > 125.0f) return false;
  celsius = result;
  return true;
}
