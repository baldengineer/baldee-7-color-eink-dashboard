# HA eInk on the Unexpected Maker FeatherS3 Neo

[FeatherS3Neo.ino](FeatherS3Neo.ino) runs the [Home Assistant dashboard](../../README.md) on the [UM FeatherS3 Neo](https://esp32s3.com/feathers3neo.html). It uses the same [retained MQTT snapshot](../../home-assistant/eink-snapshot.yaml), screen layouts, refresh limits and tap controls as the other boards. Home Assistant discovers **eInk Dashboard FeatherS3 Neo** with a device ID derived from its Wi-Fi MAC.

For a wall-mounted build, use the [FeatherS3 Neo enclosure and placement template](../../enclosure/feathers3-neo/README.md). The frame leaves USB-C accessible, and the backplate has room for outward-facing right-angle headers and Dupont leads.

The [OTA implementation plan](../../home-assistant/feathers3-neo-ota-plan.md) describes proposed firmware updates through the normal Home Assistant check-in. The current sketch still requires USB for updates.

## Wiring

Disconnect USB and the battery before wiring. If moving the panel between boards, allow at least 180 seconds after the last hibernation and disconnect the previous controller. Each board keeps its own refresh history.

Use the 3.3 V wiring for the [Waveshare 5.65-inch (F) driver module](https://www.waveshare.com/wiki/5.65inch_e-Paper_Module_%28F%29_Manual). Match signal labels on the eight-wire cable. Keep 5 V off the GPIO pins, including BUSY.

| Waveshare | FeatherS3 Neo | GPIO |
| --- | --- | --- |
| VCC | 3V3 | — |
| GND | GND | — |
| DIN | MO / MOSI | 35 |
| CLK | SCK | 36 |
| CS | A5 | 5 |
| DC | A4 | 6 |
| RST | A3 | 12 |
| BUSY | A2 | 14 |

The [Arduino variant](https://github.com/espressif/arduino-esp32/blob/3.3.11/variants/um_feathers3neo/pins_arduino.h) defines these aliases. SPI runs at 2 MHz. Leave MISO disconnected.

Plug optional Modulino Thermo and Movement into STEMMA QT (`Wire`, SDA 8, SCL 9). For taps, also connect [Movement J3 INT1](https://docs.arduino.cc/resources/schematics/ABX00101-schematics.pdf) to **A1 / GPIO18**. With only a Qwiic cable, build with `-DHA_EINK_USE_INT1=0` to poll Movement instead. Polling every 40 ms prevents deep sleep while Movement is present. The blue LED on GPIO13 gives two slow flashes for an immediate command or five fast flashes for a deferred command or fault. The RGB matrix and pixel stay off.

### Checking taps on battery

In Home Assistant, open **eInk Dashboard FeatherS3 Neo → Diagnostic** and compare **INT1 wakes**, **Detected taps** and the three read counters across check-ins. The firmware retries failed tap-source reads after 2 ms and 5 ms. **Movement mode** shows whether interrupt wake is enabled, and **INT1 high** samples A1 during reporting. See the [tap diagnostics table](../../home-assistant/huzzah32-plan.md#tap-diagnostics) for the counter definitions and a single-tap test.

## Build and upload

1. Install Espressif's **esp32** platform (tested with 3.3.11) and GxEPD2, Adafruit GFX, Adafruit BusIO, ArduinoMqttClient and ArduinoJson 7.
2. Copy both [FeatherS3Neo](.) and [HAeInk](../HAeInk) as sibling folders to a private, unsynced directory. The Neo sketch includes the shared dashboard source directly. Put `arduino_secrets.h` in **FeatherS3Neo** using the [ESP32 settings and TLS example](../../HUZZAH32.md#build-a-private-copy). Keep compiled binaries private.
3. Select **UM FeatherS3 Neo** and the board's port in the Arduino IDE, or run the following from the private parent directory. Replace `COM28` if the port changes.

   ```powershell
   arduino-cli compile --fqbn esp32:esp32:um_feathers3neo --output-dir out/FeatherS3Neo FeatherS3Neo
   arduino-cli upload --fqbn esp32:esp32:um_feathers3neo --port COM28 --input-dir out/FeatherS3Neo FeatherS3Neo
   ```

At 115200 baud, look for clock sync, an MQTT subscription, a fresh sample, 28 pages and panel hibernation. A first automatic frame can take three minutes to start. A panel fault stops writes until reset. If you powered up without the display, disconnect power, finish wiring and restart the board.

With USB CDC enabled, the Neo drops log output when the transmit buffer fills so logging cannot hold up a panel refresh. To check this, leave USB connected and close the serial monitor. In Home Assistant, verify that **Last display refresh** advances after successive quarter-hour snapshots and **Display fault** stays off. Allow one more Wi-Fi check-in for the new refresh time to appear.

If the upload verifies but serial shows `waiting for download`, release BOOT and press RESET once. After a manual bootloader entry, [USB Serial/JTAG can retain the download strap](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/troubleshooting.html). A full reset with `esptool --chip esp32s3 --port COM28 --after watchdog-reset flash-id` also starts the installed firmware without rewriting flash.

## Power

Wi-Fi checks in every 60 seconds by default. Use `--build-property compiler.cpp.extra_flags=-DHA_EINK_UPDATE_SECONDS=900` when compiling for a 15-minute interval. While VBUS is present on GPIO15 the CPU stays awake to keep [native USB serial](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/usb-serial-jtag-console.html#sleep-mode-considerations) available. Wi-Fi still shuts down between check-ins. On battery, the [ESP32 sleep and recovery logic](../../HUZZAH32.md#sleep-and-persistence) uses the timer and optional INT1 on GPIO18. If you reconnect USB during deep sleep, allow time for the next wake.

The battery reading uses GPIO2 and the [onboard divider](https://github.com/UnexpectedMaker/esp32s3/blob/main/schematics/schematic-feathers3-neo.pdf) (R2 = 442 kΩ, R5 = 160 kΩ). The reported voltage is meaningful only with a battery attached. It does not indicate charge percentage.
