# HA eInk on the Adafruit HUZZAH ESP8266

Start with the **Feather HUZZAH ESP8266** for USB power and automatic uploads. The **HUZZAH ESP8266 breakout** runs the same [dashboard](firmware/HAeInk/HAeInk.ino) with the same GPIO numbers. The [board adapter](firmware/HAeInk/Huzzah8266.h) uses the same pin map on both.

## Wiring

Disconnect power before wiring. When moving a panel between controllers, let it rest for **180 seconds** after its last hibernation and disconnect the previous controller completely.

Use the eight-pin cable on the [Waveshare 5.65-inch (F) module](https://www.waveshare.com/5.65inch-e-Paper-Module-F.htm). Use **3.3 V power and logic** throughout the display and sensor wiring.

| Module | VCC | GND | DIN | CLK | CS | DC | RST | BUSY |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Either HUZZAH | 3V | GND | 13 | 14 | 2 | 15 | 16 | 12 |

- Add **3.3 kΩ from DC (GPIO15) to GND** and **1 kΩ from panel RST (GPIO16) to 3V**. These follow [GxEPD2's advice for level converters and reset circuits](https://github.com/ZinggJM/GxEPD2/blob/1.6.9/README.md#important-note). The usual SS pin, GPIO15, carries DC here. [Normal boot](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html) requires GPIO15 low and GPIO0 and GPIO2 high.
- **Leave the HUZZAH's RST pin separate.** Remove any GPIO16-to-RST deep-sleep jumper. GPIO16 resets only the panel. The display uses hardware SPI at 2 MHz. [GxEPD2 configures GPIO12 as the BUSY input after starting SPI](https://github.com/ZinggJM/GxEPD2/blob/1.6.9/src/GxEPD2_EPD.cpp#L61-L83), so leave other MISO devices off this bus.
- Optional Modulino Thermo and Movement share 3V, GND, SDA (GPIO4) and SCL (GPIO5) via a Qwiic breakout cable. Leave INT1 disconnected. Check the [Feather pinout](https://learn.adafruit.com/adafruit-feather-huzzah-esp8266/pinouts) or [breakout pinout](https://learn.adafruit.com/adafruit-huzzah-esp8266-breakout/pinouts). Rev A breakouts have the 4 and 5 labels swapped.

## Build and upload

1. Install [ESP8266 Arduino core 3.1.2](https://arduino-esp8266.readthedocs.io/en/3.1.2/installing.html) and select **Adafruit Feather HUZZAH ESP8266** for either board. Core 2.7.4 lacks the board identifier used here. Install GxEPD2 1.6.9, Adafruit GFX 1.12.6, Adafruit BusIO 1.17.4, ArduinoMqttClient 0.1.8 and ArduinoJson 7.3.2.
2. **Try the [standalone display test](firmware/DisplayTest/DisplayTest.ino) first.** Upload as described below. It needs no credentials or sensors. It waits three minutes before each of three frames and clears the dashboard's RTC history before the first frame. Check the seven colors, diagonal lines and page seams. Expect `Pages sent: 56` and one physical refresh per frame. The standalone MQTT test is Uno-only.
3. Use the existing [Home Assistant snapshot automation](home-assistant/eink-snapshot.yaml). Copy the entire [HAeInk folder](firmware/HAeInk) outside the repository and synced folders. Create `arduino_secrets.h` beside the private sketch. Keep the settings and compiled firmware private.

   ```cpp
   #define SECRET_SSID "your-wifi-name"
   #define SECRET_PASS "your-wifi-password"
   #define MQTT_HOST "mqtt.example.net"
   #define MQTT_PORT 8883
   #define MQTT_USER "dashboard"
   #define MQTT_PASS "your-mqtt-password"
   #define MQTT_TLS 1
   static const char MQTT_CA_CERT[] PROGMEM = R"PEM(-----BEGIN CERTIFICATE-----
   replace-with-base64-certificate
   -----END CERTIFICATE-----
   )PEM";
   ```

   Use the broker's DNS name and the full public PEM certificate of its trusted CA. Allow NTP to `162.159.200.123` on UDP port 123 for [TLS certificate validation](https://arduino-esp8266.readthedocs.io/en/3.1.2/esp8266wifi/bearssl-client-secure-class.html#setx509time-time-t-now). For a plain MQTT broker, set `MQTT_TLS` to `0`, use its port (typically 1883) and omit the certificate. This sends credentials and data in clear text.

4. Compile in the IDE or run `arduino-cli compile --fqbn esp8266:esp8266:huzzah HAeInk` from the private copy's parent directory. Select the correct serial port and start at 115200 baud.
   - **[Feather](https://learn.adafruit.com/adafruit-feather-huzzah-esp8266/using-arduino-ide)** — Connect a USB data cable and upload.
   - **[Breakout](https://learn.adafruit.com/adafruit-huzzah-esp8266-breakout/using-arduino-ide)** — Use a 3.3 V logic USB-to-serial adapter with common GND, TX to RX and RX to TX. Supply regulated 5 V to **V+** with enough current for Wi-Fi peaks and the display. Hold GPIO0, press and release RESET, then release GPIO0. Upload and tap RESET to run.

## Power and refresh limits

The Wi-Fi modem sleeps between check-ins. The CPU stays available to poll Movement over I²C. There is no deep sleep or interrupt wake. Start with 60-second check-ins and change `HA_EINK_UPDATE_SECONDS` in [PowerConfig.h](firmware/HAeInk/PowerConfig.h) to `900` for 15 minutes.

The dashboard reserves the last eight bytes of [RTC user memory](https://arduino-esp8266.readthedocs.io/en/3.1.2/libraries.html#esp-specific-apis) for a UTC panel sleep bound and CRC. Refresh history makes no flash writes. After a warm reset, a valid record and NTP sync can credit elapsed rest. After power loss or an invalid record, allow **180 seconds for automatic updates** or **30 seconds for a tap**. The shorter interval is the project's [manual exception](README.md#tap-timing-and-feedback).

## Bench checks

- At 115200 baud, look for NTP sync, a subscription, a `FRESH` snapshot, `Pages sent: 56`, successful refresh and power-off timings, then hibernation. The dashboard renders eight rows at a time in a 2,400-byte buffer. Check that repeated snapshots leave the panel asleep. Verify the 3.3 V rail during Wi-Fi join and refresh.
- Try the [tap controls](README.md#tap-controls). The red LED on GPIO0 uses an active-low open-drain output. Two slow flashes mean ready and five fast flashes mean deferred or faulted. The blue LED on GPIO2 can flicker with CS activity.
- With MQTT discovery enabled, look for **eInk Dashboard HUZZAH ESP8266** with ten entities per board, including **Updates paused**. Each Wi-Fi MAC has its own device ID. Frame temperature and humidity stay unknown without Thermo. MCU temperature and battery voltage are unavailable.
- Check several reconnects with the actual broker and CA, watch free heap during TLS, and verify that an untrusted CA fails. Hardware operation and battery life still need bench testing.
