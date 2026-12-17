#pragma once

#ifdef ARDUINO
#include <Wire.h>
#endif

#if defined(ARDUINO_FEATHER_ESP32) || defined(ARDUINO_FEATHERS3NEO) || defined(ARDUINO_ESP8266_ADAFRUIT_HUZZAH)
static auto& modulinoWire = Wire;
#else
static auto& modulinoWire = Wire1;
#endif
