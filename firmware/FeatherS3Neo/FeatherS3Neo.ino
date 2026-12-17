// Unexpected Maker FeatherS3 Neo, esp32:esp32:um_feathers3neo.
#if !defined(ARDUINO_FEATHERS3NEO)
#error "Select UM FeatherS3 Neo in the Espressif esp32 board package"
#endif
#include "arduino_secrets.h"

// Keep the four control lines together on the analog header. A1 is INT1.
constexpr uint8_t kCS = A5, kDC = A4, kReset = A3, kBusy = A2;
static_assert(MOSI == 35 && SCK == 36 && kCS == 5 && kDC == 6 && kReset == 12 && kBusy == 14,
              "Check FeatherS3 Neo panel wiring for this board definition");
static_assert(SDA == 8 && SCL == 9 && A1 == 18 && LED_BUILTIN == 13 &&
              VBUS_SENSE == 15 && RGB_PWR == 39, "Check FeatherS3 Neo peripherals");

inline void configureBoard() {
#if ARDUINO_USB_CDC_ON_BOOT
  // GxEPD2 logs inside timed panel operations. Drop USB output if the host
  // stops reading so a full transmit buffer cannot trigger a display fault.
  Serial.setTxTimeoutMs(0);
#endif
  // Tap feedback uses the blue LED. Leave the RGB matrix and pixel unpowered.
  pinMode(RGB_PWR, OUTPUT);
  digitalWrite(RGB_PWR, LOW);
  Serial.println("Unexpected Maker FeatherS3 Neo / HA eInk dashboard");
}

// Share the scheduler, panel driver, MQTT client and retained state.
#define HA_EINK_NEO_SKETCH
#include "../HAeInk/HAeInk.ino"
