# HA eInk on the Adafruit HUZZAH32

Select **Adafruit ESP32 Feather** for the [original HUZZAH32, product 3405](https://www.adafruit.com/product/3405). Its board ID is `esp32:esp32:featheresp32`. The ESP32-S2, S3 and Feather V2 have different board definitions.

[HAeInk.ino](firmware/HAeInk/HAeInk.ino) builds for either this Feather or the Arduino UNO R4 WiFi. The two targets share snapshot validation, display layout, refresh limits, sensors and network scheduling. [Huzzah32.h](firmware/HAeInk/Huzzah32.h) and [UnoR4.h](firmware/HAeInk/UnoR4.h) select the board hardware. The standalone display and MQTT test sketches remain Uno-specific.

## Wire with power disconnected

If moving one display between controllers, let it rest for **at least 180 seconds after the last hibernation** before powering up the next controller. Each board remembers only its own last refresh. Disconnect the old controller completely. The Uno mounting pattern also needs a mechanical adapter or new backplate.

Use the eight-pin cable on the [Waveshare 5.65-inch (F) module](https://www.waveshare.com/wiki/5.65inch_e-Paper_Module_%28F%29_Manual#Working_With_Raspberry_Pi). Follow its Raspberry Pi example for 3.3 V power and logic. Match the signal labels on the cable.

| Module | VCC | GND | DIN | CLK | CS | DC | RST | BUSY |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| HUZZAH32 | 3V | GND | MOSI (18) | SCK (5) | 33 | 27 | 32 | 14 |

- Keep 5 V off the [Feather GPIO](https://learn.adafruit.com/adafruit-huzzah32-esp32-feather/pinouts), including BUSY. The module uses hardware SPI at 2 MHz. MISO is unused.
- Optional Modulino Thermo and Movement share `Wire`. Use a [Qwiic breakout cable](https://www.adafruit.com/product/4209) for 3V, GND, SDA (23) and SCL (22), then daisy-chain the sensors. Keep Thermo's factory address. Movement needs no extra wire.
- The red LED on GPIO 13 gives the [tap feedback](README.md#tap-controls). Two slow flashes mean ready and five fast flashes mean deferred or faulted.

## Build a private copy

1. Install Espressif's **esp32** Arduino platform (tested with 3.3.11). The library versions used here are GxEPD2 1.6.9, Adafruit GFX 1.12.6, Adafruit BusIO 1.17.4, ArduinoMqttClient 0.1.8 and ArduinoJson 7.3.2.
2. Copy the whole [HAeInk folder](firmware/HAeInk) outside the repository and any synced folders. Keep the private settings and binaries there. Add `arduino_secrets.h` beside the sketch, using the broker's actual DNS name and a trusted issuing CA. Replace the example text with the complete PEM certificate. Never include a CA private key.

   ```cpp
   #define SECRET_SSID "your-wifi-name"
   #define SECRET_PASS "your-wifi-password"
   #define MQTT_HOST "mqtt.example.net"
   #define MQTT_PORT 8883
   #define MQTT_USER "dashboard"
   #define MQTT_PASS "your-mqtt-password"
   #define MQTT_TLS 1
   static const char MQTT_CA_CERT[] = R"PEM(-----BEGIN CERTIFICATE-----
   replace-with-base64-certificate
   -----END CERTIFICATE-----
   )PEM";
   ```

   TLS requires a successful clock sync before connecting. Allow UDP port 123 to `162.159.200.123`. A broker configured for plain TCP uses `MQTT_TLS 0` and its plain port, typically 1883. That setting sends data and credentials in clear text and omits the CA requirement.
3. Select **Adafruit ESP32 Feather** in the Arduino IDE or compile from the private copy's parent directory with `arduino-cli compile --fqbn esp32:esp32:featheresp32 HAeInk`. To build the Uno, use `arduino:renesas_uno:unor4wifi` and [its settings](README.md#set-up-the-dashboard).
4. Start with the default 60-second check-in. Set `HA_EINK_UPDATE_SECONDS` to `900` in [PowerConfig.h](firmware/HAeInk/PowerConfig.h) for deployment. See the [Home Assistant plan](home-assistant/huzzah32-plan.md) for the nine discovered entities and the checks for running both boards together.

## Sleep and persistence

The Feather joins Wi-Fi, reads the retained snapshot, sends diagnostics and disconnects before drawing. It turns off Wi-Fi and uses [timer-driven light sleep](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/sleep_modes.html) to preserve RAM, the selected view and the six-hour graph. Movement is polled every 40 ms while idle and every 10 ms during a gesture. Without Movement the main loop checks serial at least once a second while idle. A serial `r` can be missed during sleep. Set `HA_EINK_ALWAYS_AWAKE=1` for continuous Wi-Fi and serial bench work.

The [NVS record](firmware/HAeInk/HuzzahHistory.h) in namespace `haeink`, key `sleep_v1`, stores an upper bound on the UTC hibernation time and a checksum. A verified zero-time marker precedes each frame. A missing, incomplete or invalid record keeps both boot waits. Storage errors that prevent reading or marking a frame stop drawing and set the fault diagnostic. A successful time sync can credit a prior rest. Automatic refreshes wait 180 seconds and taps retain the project's shorter 30-second exception.

## Regression checks

Compile each [host test](tests) separately as C++17 with assertions enabled. Add ArduinoJson 7's `src` directory to the include path for `diagnostics.cpp`.

- [Board tests](tests/huzzah-board.cpp) simulate Wi-Fi shutdown, rejected sleep and LED timing. [History tests](tests/huzzah-history.cpp) simulate NVS failures and resets between writes.
- Run `modulino.cpp` and `diagnostics.cpp` both with and without `-DARDUINO_FEATHER_ESP32`. Repeat both diagnostics builds and `power-schedule.cpp` with `-DHA_EINK_UPDATE_SECONDS=900`.
- Compile the dashboard for both board IDs. On the Feather check TLS at 60 seconds and plain MQTT at 900 seconds. Arduino CLI accepts `--build-property compiler.cpp.extra_flags=-DHA_EINK_UPDATE_SECONDS=900`. Use temporary credentials for compile-only checks.

## Bench checks before battery deployment

- At 115200 baud, verify NTP, MQTT, a fresh timestamp, Wi-Fi shutdown, 28 pages, BUSY transitions and hibernation. Allow the full boot wait with an empty history. A duplicate snapshot should leave the panel asleep.
- Verify a double tap switches views and a triple tap redraws. Check both LED patterns, including a tap during the guard time. Verify behavior with either sensor absent.
- Check reconnects across several check-ins and a network outage. Test that an untrusted CA fails closed. Check the stale screen after 35 minutes without fresh data and recovery after the next valid publication.
- Verify the 3.3 V rail during Wi-Fi join and panel refresh, then measure board and peripheral current during sleep. The Uno power budget and ESP32-S2 sleep figures do not apply to this board. No HUZZAH32 bench current or battery life has been measured here.
