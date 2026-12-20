# HA eInk on the Unexpected Maker FeatherS3 Neo

[FeatherS3Neo.ino](FeatherS3Neo.ino) runs the [Home Assistant dashboard](../../README.md) on the [UM FeatherS3 Neo](https://esp32s3.com/feathers3neo.html). It uses the same [retained MQTT snapshot](../../home-assistant/eink-snapshot.yaml), screen layouts, refresh limits and tap controls as the other boards. Home Assistant discovers **eInk Dashboard FeatherS3 Neo** with a device ID derived from its Wi-Fi MAC.

For a wall-mounted build, use the [FeatherS3 Neo enclosure and placement template](../../enclosure/feathers3-neo/README.md). The frame leaves USB-C accessible, and the backplate has room for outward-facing right-angle headers and Dupont leads.

The Neo optionally installs signed firmware during a [Home Assistant check-in](#over-the-air-updates). The first installation still requires USB.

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

### Reset diagnosis

Open **eInk Dashboard FeatherS3 Neo → Diagnostic → Reset reason** in Home Assistant. Check its history alongside **Uptime** and **Battery voltage**. Each check-in reports the cause of the most recent restart. Normal timer and tap wakes preserve it. **Sleep recovery** means the controller woke from deep sleep without a usable saved session.

**Brownout** means the ESP32-S3 reported a brownout reset. **Power glitch** is a separate [Espressif reset reason](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/system/misc_system_api.html#_CPPv418esp_reset_reason_t). **Power on** can follow a complete loss of supply. Low voltage can also pause the display without resetting the controller. A reset that happens before the next MQTT check-in can replace an earlier cause before Home Assistant sees it.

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

## Over-the-air updates

1. Follow the [private release guide](../../tools/README.md) to create the signing key, local HTTPS identity and device header, then build and upload the first numbered release by USB. Use an authenticated TLS broker and the 8 MB default partition scheme. The release tool enables `HA_EINK_OTA=1` and sets `HA_EINK_BUILD`. Ordinary Arduino builds leave OTA disabled.
2. Install the [Neo HA package](../../home-assistant/neo-ota.md) with the board's MQTT ID. Verify **Firmware build** and **OTA stage** on the existing Neo device before attempting an upgrade.
3. Build a higher-numbered release, start the private HTTPS server and run **Queue Neo update** with that number in HA. The board checks at its usual 60- or 900-second interval. A waiting job can be canceled and expires after 24 hours. HA shows why an update is deferred.
4. Once the signed metadata and power checks pass and the panel has rested 180 seconds, the board draws a temporary dashboard with a bottom line such as ` (3:07 PM): Update In Progress`. It uses synchronized Chicago time by default. Define `HA_EINK_OTA_TZ` as a POSIX time zone string in the private header to change it. The last HA sample and its original footer are preserved during drawing.
5. After successful hibernation and a verified history write, the Neo reconnects and writes the verified release to its inactive slot. The first boot must check in successfully within 90 seconds or the device attempts rollback. Keep the broker and Wi-Fi available. Check HA for the result. The normal screen returns on the next permitted refresh, which can be a few minutes later.

### Battery minimum over serial

**Battery updates are enabled at 3.600 V or higher by default.** The firmware compares the unrounded local reading, including under Wi-Fi load. Missing or unstable readings defer an update on battery. USB power detected on GPIO15 bypasses this OTA minimum. The existing low-battery screen hold at 3.4 V and recovery at 3.5 V still apply on both power sources.

With OTA enabled, use the USB serial monitor at **115200 baud** with a newline or carriage return. The setting is local to this Neo and persists in NVS across sleep, resets and firmware updates. A full flash erase returns it to the default.

| Command | Effect |
| --- | --- |
| `ota min` | Print the saved minimum in volts. |
| `ota min 3.70` | Set 3.700 V. The accepted range is 3.500–4.200 V with one to three decimal places. |
| `ota min default` | Restore 3.600 V. |
| `r` | Request the existing MQTT replay. |

Verify a changed value with `ota min` after reboot. Check the supply under load on the actual battery before relying on unattended updates. A battery above the minimum can still dip during a flash write.

### Bench and recovery

To test without writing an OTA image, compile the private USB sketch with `-DHA_EINK_OTA=1 -DHA_EINK_BUILD=1 -DHA_EINK_OTA_DRY_RUN=1` in `compiler.cpp.extra_flags`. Queue a build greater than 1 with signed metadata. The Neo verifies the manifest and signature, checks power, draws the update footer, then reports `failed` with reason `dry_run`. It never requests the firmware file. Install the normal bootstrap by USB before testing a real upgrade. Only installer builds can be signed by the release tool.

If the dashboard already uses a password-protected broker without TLS, adding `-DHA_EINK_OTA_DRY_RUN_PLAIN_MQTT=1` permits that connection for a USB dry run only. MQTT credentials and traffic remain unencrypted on the LAN. The Neo still requires verified HTTPS for metadata and checks the release signature. Installer builds always require MQTT TLS.

For a failed attempt check the job's reason in HA. Fix the cause and queue a new job. A display fault requires a reset after correcting the hardware issue. If the Neo cannot check in, use a known-good USB build with the same partition layout. See the [implementation and bench checklist](../../home-assistant/feathers3-neo-ota-plan.md) for failure tests.

### Offline checks

Compile each of [neo-ota-policy.cpp](../../tests/neo-ota-policy.cpp), [neo-ota-transfer.cpp](../../tests/neo-ota-transfer.cpp) and [neo-ota-lifecycle.cpp](../../tests/neo-ota-lifecycle.cpp) as a C++17 host executable with assertions enabled and ArduinoJson 7's `src` on the include path. Repeat the lifecycle test with `-DHA_EINK_OTA_DRY_RUN=1` and with `-DHA_EINK_ALWAYS_AWAKE=1` at `-DHA_EINK_UPDATE_SECONDS=900`. The tests simulate the device, broker, panel and flash. Run the [HA tests](../../home-assistant/neo-ota.md#recovery-and-verification) and [release tests](../../tests/test_neo_ota_release.py) before building a release.

For a non-TLS broker, compile the lifecycle test with `-DMQTT_TLS=0 -DHA_EINK_OTA_DRY_RUN=1 -DHA_EINK_OTA_DRY_RUN_PLAIN_MQTT=1`. It should pass. Removing either dry-run flag must make compilation fail.

## Power

Wi-Fi checks in every 60 seconds by default. Use `--build-property compiler.cpp.extra_flags=-DHA_EINK_UPDATE_SECONDS=900` when compiling for a 15-minute interval. While VBUS is present on GPIO15 the CPU stays awake to keep [native USB serial](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/usb-serial-jtag-console.html#sleep-mode-considerations) available. Wi-Fi still shuts down between check-ins. On battery, the [ESP32 sleep and recovery logic](../../HUZZAH32.md#sleep-and-persistence) uses the timer and optional INT1 on GPIO18. If you reconnect USB during deep sleep, allow time for the next wake.

The battery reading uses GPIO2 and the [onboard divider](https://github.com/UnexpectedMaker/esp32s3/blob/main/schematics/schematic-feathers3-neo.pdf) (R2 = 442 kΩ, R5 = 160 kΩ). The Neo averages 16 samples and waits 250 ms between conversions for the divider to settle. Each complete battery check takes about 3.75 seconds, including checks during Wi-Fi operation and OTA updates. The reported voltage is meaningful only with a battery attached. It does not indicate charge percentage.
