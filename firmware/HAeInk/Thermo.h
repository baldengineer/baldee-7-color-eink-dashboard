#pragma once

#include <stdint.h>
#ifdef ARDUINO
#include "ModulinoBus.h"
#endif

// Modulino Thermo (ABX00103) with the factory address jumper setting.
// Both revisions supply temperature and humidity in a single conversion.
class Thermo {
#if defined(ARDUINO) || defined(THERMO_WIRE_TEST)
  static constexpr uint8_t gxht = 0x45, hs = 0x44;
  uint8_t detected = 0;

  static uint8_t requestGXHT() {
    modulinoWire.beginTransmission(gxht);
    modulinoWire.write(0x24);  // high repeatability, no clock stretching
    modulinoWire.write(uint8_t(0));
    return modulinoWire.endTransmission();
  }
#endif

 public:
#if defined(ARDUINO) || defined(THERMO_WIRE_TEST)
  uint8_t address() const { return detected; }

  bool read(float& celsius, float& humidity) {
    detected = 0;
#if defined(ARDUINO_ARCH_ESP32)
    // ESP32 Wire can return 4 for a NACK on a data write. Its address-only
    // probe reports a missing device as 2, distinct from a bus timeout.
    modulinoWire.beginTransmission(gxht);
    const uint8_t status = modulinoWire.endTransmission();
    if (status == 0 && requestGXHT() != 0) return false;
#else
    const uint8_t status = requestGXHT();
#endif
    if (status == 2) {
      modulinoWire.beginTransmission(hs);
#if !defined(ARDUINO_ARCH_ESP32)
      modulinoWire.write(uint8_t(0));  // measurement request as in Arduino_HS300x
#endif
      // On ESP32 the address-only write also starts an HS3003 conversion.
      if (modulinoWire.endTransmission() != 0) return false;
    } else if (status != 0) {
      return false;
    }

    const bool modern = status == 0;
    detected = modern ? gxht : hs;
    delay(modern ? 20 : 40);  // GXHT30C up to 15.5 ms, HS3003 nominally 33.9 ms
    const uint8_t count = modern ? 6 : 4;
    if (modulinoWire.requestFrom(detected, count) != count) return false;
    uint8_t data[6];
    for (uint8_t i = 0; i < count; ++i) {
      const int value = modulinoWire.read();
      if (value < 0) return false;
      data[i] = uint8_t(value);
    }
    return modern ? decodeGXHT30C(data, celsius, humidity)
                  : decodeHS3003(data, celsius, humidity);
  }
#endif

  // V0.5 and later, six bytes. Each big-endian word has its own CRC.
  static bool decodeGXHT30C(const uint8_t* data, float& celsius, float& humidity) {
    if (!validCRC(data) || !validCRC(data + 3)) return false;
    celsius = 175.0f * bigEndian(data) / 65535.0f - 45.0f;
    humidity = 100.0f * bigEndian(data + 3) / 65535.0f;
    return true;
  }

  // Earlier boards, four bytes. Status 00 means a fresh conversion.
  static bool decodeHS3003(const uint8_t* data, float& celsius, float& humidity) {
    if (data[0] & 0xc0) return false;
    humidity = 100.0f * bigEndian(data) / 16383.0f;
    celsius = 165.0f * (bigEndian(data + 2) >> 2) / 16383.0f - 40.0f;
    return true;
  }

 private:
  static uint16_t bigEndian(const uint8_t* data) {
    return (uint16_t(data[0]) << 8) | data[1];
  }

  static bool validCRC(const uint8_t* data) {
    uint8_t crc = 0xff;
    for (int i = 0; i < 2; ++i) {
      crc ^= data[i];
      for (int bit = 0; bit < 8; ++bit) {
        crc = (crc << 1) ^ ((crc & 0x80) ? 0x31 : 0);
      }
    }
    return crc == data[2];
  }
};
