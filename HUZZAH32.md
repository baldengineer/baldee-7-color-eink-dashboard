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
- Optional Modulino Thermo and Movement share `Wire`. Use a [Qwiic breakout cable](https://www.adafruit.com/product/4209) for 3V, GND, SDA (23) and SCL (22), then daisy-chain the sensors. Keep Thermo's factory address.
- **For immediate tap wake, connect [Movement J3 INT1](https://docs.arduino.cc/resources/schematics/ABX00101-schematics.pdf) to Feather A1 (GPIO 25).** This extra wire carries a 3.3 V signal. Qwiic provides the common ground and keeps Movement powered while the Feather sleeps. Follow the INT1 label on your module. The Uno continues to use Qwiic alone.
- The red LED on GPIO 13 gives the [tap feedback](README.md#tap-controls). Two slow flashes mean ready and five fast flashes mean deferred or faulted.

## Battery voltage

The original HUZZAH32 [measures VBAT on A13 (GPIO 35)](https://learn.adafruit.com/adafruit-huzzah32-esp32-feather/power-management). The [board schematic](https://github.com/adafruit/Adafruit-HUZZAH32-ESP32-Feather-PCB/blob/master/Adafruit%20HUZZAH32%20ESP32%20Feather.sch) shows two 100 kΩ resistors, R1 and R3, that halve VBAT at the ADC. The divider stays connected. No external divider, switching transistor or extra wire is needed.

At each Wi-Fi check-in the Feather reports the estimated battery terminal voltage in volts as `battery_v`. The [ADC routine](firmware/HAeInk/HuzzahBattery.h) averages 16 samples. Implausible or unstable readings produce `null`. The voltage alone cannot establish charge percentage or charging status. With USB power alone the battery input can float or show a plausible charger voltage, so disregard the value until a battery is connected.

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
4. The default build uses the INT1 wire for immediate tap wake. **For Qwiic-only Movement wiring**, compile with `-DHA_EINK_USE_INT1=0` to poll every 40 ms while idle. For example, run `arduino-cli compile --fqbn esp32:esp32:featheresp32 --build-property compiler.cpp.extra_flags=-DHA_EINK_USE_INT1=0 HAeInk`.
5. Start with the default 60-second check-in. Set `HA_EINK_UPDATE_SECONDS` to `900` in [PowerConfig.h](firmware/HAeInk/PowerConfig.h) for deployment. See the [Home Assistant plan](home-assistant/huzzah32-plan.md) for the ten discovered entities and the checks for running both boards together.

## Sleep and persistence

The Feather joins Wi-Fi, reads the retained snapshot, sends diagnostics and disconnects before drawing. With Wi-Fi off it uses [light sleep](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/sleep_modes.html). The CPU resumes without rebooting, preserving the selected view, six-hour graph and uptime.

The first tap latches INT1 high and wakes the Feather. Reading Movement's tap register clears the latch. The firmware then polls every 10 ms to count the rest of the gesture. A double tap changes the view and a triple tap requests a redraw from cached data. Taps can still be missed during a blocking reconnect or panel refresh.

While idle, the firmware checks the sensor once a minute for disconnects. A missing sensor is retried every 30 seconds. If the line stays high without a tap, the firmware logs a warning and falls back to polling until reset. An absent INT1 wire can look like a quiet frame, so choose the Qwiic-only build for that wiring.

The wake timer covers other deadlines, including panel rest, data expiry, one-minute Thermo readings and the 60- or 900-second network schedule. A serial `r` can be missed during sleep. Set `HA_EINK_ALWAYS_AWAKE=1` for continuous Wi-Fi and serial bench work.

The [NVS record](firmware/HAeInk/HuzzahHistory.h) in namespace `haeink`, key `sleep_v1`, stores an upper bound on the UTC hibernation time and a checksum. A verified zero-time marker precedes each frame. A missing, incomplete or invalid record keeps both boot waits. Storage errors that prevent reading or marking a frame stop drawing and set the fault diagnostic. A successful time sync can credit a prior rest. Automatic refreshes wait 180 seconds and taps retain the project's shorter 30-second exception.

## Regression checks

Compile each [host test](tests) separately as C++17 with assertions enabled. Add ArduinoJson 7's `src` directory to the include path for `diagnostics.cpp`.

- [Board tests](tests/huzzah-board.cpp) simulate Wi-Fi shutdown, rejected sleep and LED timing. [History tests](tests/huzzah-history.cpp) simulate NVS failures and resets between writes. [Battery tests](tests/huzzah-battery.cpp) check the divider scaling and rejection of unstable readings.
- Run [battery sampling tests](tests/huzzah-battery.cpp), `modulino.cpp` and `diagnostics.cpp` with `-DARDUINO_FEATHER_ESP32`. Repeat `diagnostics.cpp` and `power-schedule.cpp` with `-DHA_EINK_UPDATE_SECONDS=900`.
- Compile the Feather with TLS at 60 seconds and plain MQTT at 900 seconds. Arduino CLI accepts `--build-property compiler.cpp.extra_flags=-DHA_EINK_UPDATE_SECONDS=900`. Use temporary credentials for compile-only checks.

## Bench checks before battery deployment

- At 115200 baud, verify NTP, MQTT, a fresh timestamp, Wi-Fi shutdown, 28 pages, BUSY transitions and hibernation. Allow the full boot wait with an empty history. A duplicate snapshot should leave the panel asleep.
- Between scheduled check-ins, verify a double tap wakes the Feather and switches views, and a triple tap redraws. Check that INT1 returns low after the tap register is read, uptime continues and the graph survives. Check both LED patterns, including a tap during the guard time. Repeat with either sensor absent and try the polling build with INT1 disconnected.
- With a battery connected, compare the Home Assistant **Battery voltage** reading against a meter across BAT and GND during a Wi-Fi check-in. Compare under the same load because the terminal voltage can dip during transmission.
- Check reconnects across several check-ins and a network outage. Test that an untrusted CA fails closed. Check the stale screen after 35 minutes without fresh data and recovery after the next valid publication.
- Verify the 3.3 V rail during Wi-Fi join and panel refresh, then measure board and peripheral current during sleep. The Uno power budget and ESP32-S2 sleep figures do not apply to this board. No HUZZAH32 bench current or battery life has been measured here.
