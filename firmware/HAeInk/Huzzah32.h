#pragma once

// Original Adafruit HUZZAH32 (#3405), esp32:esp32:featheresp32.
// SPI and Wire use the variant's labelled header pins.
constexpr uint8_t kCS = 33, kDC = 27, kReset = 32, kBusy = 14;
static_assert(MOSI == 18 && SCK == 5 && SDA == 23 && SCL == 22 && LED_BUILTIN == 13,
              "Check HUZZAH32 pin assignments for this board definition");

inline void configureBoard() {
  Serial.println("Adafruit HUZZAH32 / HA eInk dashboard");
}
