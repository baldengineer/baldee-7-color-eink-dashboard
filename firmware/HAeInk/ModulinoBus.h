#pragma once

#ifdef ARDUINO
#include <Wire.h>
#endif

#if defined(ARDUINO_FEATHER_ESP32)
static auto& modulinoWire = Wire;
#else
static auto& modulinoWire = Wire1;
#endif
