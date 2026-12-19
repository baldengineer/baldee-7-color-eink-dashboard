# HA eInk on the Adafruit HUZZAH32

Select **Adafruit ESP32 Feather** for the [original HUZZAH32, product 3405](https://www.adafruit.com/product/3405). Its board ID is `esp32:esp32:featheresp32`. The ESP32-S2, S3 and Feather V2 have different board definitions.

[HAeInk.ino](firmware/HAeInk/HAeInk.ino) builds for this Feather, the [HUZZAH ESP8266](HUZZAH8266.md) and the Arduino UNO R4 WiFi. The targets share snapshot validation, display layout, refresh limits, sensors and network scheduling. [Huzzah32.h](firmware/HAeInk/Huzzah32.h) selects this Feather's hardware. The standalone test sketches do not support the HUZZAH32.

## Wire with power disconnected

If moving one display between controllers, let it rest for **at least 180 seconds after the last hibernation** before powering up the next controller. Each board remembers only its own last refresh. Disconnect the old controller completely. The Uno mounting pattern also needs a mechanical adapter or new backplate.

Use the eight-pin cable on the [Waveshare 5.65-inch (F) module](https://www.waveshare.com/wiki/5.65inch_e-Paper_Module_%28F%29_Manual#Working_With_Raspberry_Pi). Follow its Raspberry Pi example for 3.3 V power and logic. Match the signal labels on the cable.

| Module | VCC | GND | DIN | CLK | CS | DC | RST | BUSY |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| HUZZAH32 | 3V | GND | MOSI (18) | SCK (5) | 33 | 27 | 32 | 14 |

- Keep 5 V off the [Feather GPIO](https://learn.adafruit.com/adafruit-huzzah32-esp32-feather/pinouts), including BUSY. The module uses hardware SPI at 2 MHz. MISO is unused.
- Optional Modulino Thermo and Movement share `Wire`. Use a [Qwiic breakout cable](https://www.adafruit.com/product/4209) for 3V, GND, SDA (23) and SCL (22), then daisy-chain the sensors. Keep Thermo's factory address.
- **For tap wake from deep sleep, connect [Movement J3 INT1](https://docs.arduino.cc/resources/schematics/ABX00101-schematics.pdf) to Feather A1 (GPIO 25).** This extra wire carries a 3.3 V signal. Qwiic provides the common ground and keeps Movement powered while the Feather sleeps. Follow the INT1 label on your module. The Uno continues to use Qwiic alone.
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

   To connect by IP when the certificate covers a DNS name, set `MQTT_HOST` to the quoted IP address and add `#define MQTT_TLS_NAME "mqtt.example.net"` with the name on the certificate. The ESP32 connects directly to the IP and verifies that name against the trusted CA. Omit `MQTT_TLS_NAME` when using a hostname for `MQTT_HOST`.

   TLS requires a successful clock sync before connecting. Allow UDP port 123 to `162.159.200.123`. A broker configured for plain TCP uses `MQTT_TLS 0` and its plain port, typically 1883. That setting sends data and credentials in clear text and omits the CA requirement.
3. Select **Adafruit ESP32 Feather** in the Arduino IDE or compile from the private copy's parent directory with `arduino-cli compile --fqbn esp32:esp32:featheresp32 HAeInk`. To build the Uno, use `arduino:renesas_uno:unor4wifi` and [its settings](README.md#set-up-the-dashboard).
4. The default build uses the INT1 wire for tap wake. **For Qwiic-only Movement wiring**, compile with `-DHA_EINK_USE_INT1=0` to poll every 40 ms while idle. For example, run `arduino-cli compile --fqbn esp32:esp32:featheresp32 --build-property compiler.cpp.extra_flags=-DHA_EINK_USE_INT1=0 HAeInk`.
5. Start with the default 60-second check-in. Set `HA_EINK_UPDATE_SECONDS` to `900` in [PowerConfig.h](firmware/HAeInk/PowerConfig.h) for deployment. See the [Home Assistant plan](home-assistant/huzzah32-plan.md) for the 17 discovered entities and the checks for running both boards together.

## Sleep and persistence

The Feather joins Wi-Fi, reads the retained snapshot, sends diagnostics and disconnects before drawing. **Deep sleep is enabled by default** for idle waits of at least five seconds with Wi-Fi off, including network retry delays. Shorter waits use [light sleep](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/sleep_modes.html) when possible. The Feather finishes any tap sequence and LED cue before entering deep sleep.

The timer wakes the Feather for the next deadline. These include panel rest, data expiry, sensor checks and the 60- or 900-second network schedule. Thermo still samples every minute, so a 15-minute network interval includes several local wakes. A wake alone doesn't trigger a connection or repaint.

With Movement connected, the first tap latches INT1 high and wakes the Feather through [EXT0 on GPIO 25](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/sleep_modes.html#external-wakeup-ext0). The firmware uses the saved sensor address to read the latched tap without reconfiguring Movement, then polls every 10 ms to finish the gesture. A double tap leaves the display alone. A triple tap redraws the dashboard from cached data. Closely spaced taps can merge while the ESP32 restarts. A blocking reconnect or panel refresh can also hide taps.

With INT1 enabled, the firmware checks Movement once a minute while idle. If the sensor is absent, the timer wakes the Feather to retry every 30 seconds. A stuck-high INT1 without a tap triggers a warning and a switch to polling. A missing INT1 wire can look like a quiet frame, so use the Qwiic-only build for that wiring. The 40 ms polling interval leaves time for light sleep only.

Deep sleep restarts the ESP32. After validating the saved state in RTC memory, the firmware restores the cached snapshot, garage temperature history, diagnostics, refresh guards and schedule. Uptime and deadlines include the elapsed time measured by the [RTC clock](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/system_time.html#rtc-timer-clock-sources), even when a tap wakes the board early. The clock can drift with temperature. Power loss and manual reset start normal boot recovery. An invalid checkpoint also starts boot recovery and disables deep sleep until reset. Sleep itself requires no flash write.

Set `HA_EINK_DEEP_SLEEP=0` to keep light sleep and scheduled Wi-Fi for comparison. A serial `r` can be missed during sleep. Set `HA_EINK_ALWAYS_AWAKE=1` for continuous Wi-Fi and serial bench work.

The [NVS record](firmware/HAeInk/HuzzahHistory.h) in namespace `haeink`, key `sleep_v1`, stores an upper bound on the UTC hibernation time and a checksum. A verified zero-time marker precedes each frame. A missing, incomplete or invalid record keeps both boot waits. Storage errors that prevent reading or marking a frame stop drawing and set the fault diagnostic. A successful time sync can credit a prior rest. Automatic refreshes wait 180 seconds and taps retain the project's shorter 30-second exception.

## Regression checks

Compile each [host test](tests) separately as C++17 with assertions enabled. Add ArduinoJson 7's `src` directory to the include path for `diagnostics.cpp` and `huzzah-sleep.cpp`.

- [Board tests](tests/huzzah-board.cpp) simulate Wi-Fi shutdown, rejected sleep and LED timing. [History tests](tests/huzzah-history.cpp) simulate NVS failures and resets between writes. [Battery tests](tests/huzzah-battery.cpp) check the divider scaling and rejection of unstable readings.
- Run [deep sleep tests](tests/huzzah-sleep.cpp), `huzzah-battery.cpp`, `modulino.cpp` and `diagnostics.cpp` with `-DARDUINO_FEATHER_ESP32`. Repeat `huzzah-sleep.cpp`, `diagnostics.cpp` and `power-schedule.cpp` with `-DHA_EINK_UPDATE_SECONDS=900`.
- Compile the Feather with TLS at 60 seconds and plain MQTT at 900 seconds. Arduino CLI accepts `--build-property compiler.cpp.extra_flags=-DHA_EINK_UPDATE_SECONDS=900`. Use temporary credentials for compile-only checks.

## Bench checks before battery deployment

- At 115200 baud, verify NTP, MQTT, a fresh timestamp, Wi-Fi shutdown, 28 pages, BUSY transitions and hibernation. Allow the full boot wait with an empty history. A duplicate snapshot should leave the panel asleep.
- After panel hibernation, probe CS (GPIO 33) and RST (GPIO 32) through deep sleep and wake. Check that both stay high until the next intended panel operation.
- At 900 seconds, check that local timer wakes preserve the dashboard, garage history and uptime without extra MQTT sessions or duplicate frames. Compare check-in times with a clock to assess drift.
- Between check-ins, try a single tap, then separate double and triple taps. Verify INT1 returns low, single and double taps leave the image alone and a triple tap redraws the dashboard. Start with taps about 250 ms apart. Compare with deep sleep disabled if fast taps go missing. Check both LED patterns and a queued redraw across the 30-second guard. Repeat with either sensor absent and try the polling build with INT1 disconnected.
- With a battery connected, compare the Home Assistant **Battery voltage** reading against a meter across BAT and GND during a Wi-Fi check-in. Compare under the same load because the terminal voltage can dip during transmission.
- Test [connection warnings](README.md#connection-warnings) separately. Disable the access point for **No WiFi**, then restore Wi-Fi and stop the broker for **No Home Assistant**. Compare the displayed IP and MAC with the router's lease. Test that an untrusted CA fails closed. With MQTT running, stop the publisher and check for **No Home Assistant** once the sample reaches 35 minutes. Resume publishing and check that the dashboard returns.
- Verify the 3.3 V rail during Wi-Fi join and panel refresh. Compare battery current with deep sleep enabled and disabled over a complete check-in interval, including sensors and wake overhead. No HUZZAH32 bench current or battery life has been measured here.
