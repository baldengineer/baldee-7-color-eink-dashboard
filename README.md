# BaldEE 7-Color eInk Dashboard

The 5.65-inch Waveshare seven-color display shows Home Assistant data. A weather icon and the outdoor and garage temperatures sit above six configurable tiles. The [adaptive dashboard](home-assistant/adaptive-dashboard.md) starts with today's date, next sun event, garage humidity, kitchen, plant light and lab. Weather, appliance and battery rules can change what appears. Optional Modulino sensors add local temperature and humidity, a temperature graph, and knock controls for switching views and refreshing.

For the 3.3 V boards, follow the wiring and build guide for the [Unexpected Maker FeatherS3 Neo](firmware/FeatherS3Neo/README.md), [Adafruit HUZZAH ESP8266 Feather or breakout](HUZZAH8266.md), or [original Adafruit HUZZAH32](HUZZAH32.md). All use the same Home Assistant snapshot. The instructions below cover the Uno.

For a wall-mounted build, [choose the enclosure for your board](enclosure/README.md). The FeatherS3 Neo and Uno R4 WiFi use different frames and backplates.

At home, Home Assistant publishes a JSON snapshot at startup, on arrival and every 15 minutes by default. The MQTT broker retains the latest message on `eink/home/v1/snapshot` at QoS 1. The Uno checks in **once a minute** during testing. It requests Wi-Fi shutdown between check-ins and sleeps between local tasks. A new snapshot queues one refresh in 28 strips of 16 rows, followed by panel hibernation.

While the [Companion App tracker](home-assistant/README.md#presence-and-display-updates) is outside Home, the frame holds its image and checks for a new snapshot every 15 minutes. Set the tracker in the publisher to your own phone before installing it.

See [power management](POWER.md) to switch to 15-minute check-ins or always-awake operation. The [power budget and measurement guide](POWER-BUDGET.md) covers the ESP32-S3 bridge, which stays awake for USB even when Wi-Fi is off.

## Tap controls

Tap controls require a Modulino Movement sensor mounted to the frame. Tap the frame away from the glass, spacing taps about a quarter of a second apart. Pause for half a second after the last tap.

| Gesture | What happens |
| --- | --- |
| **Double tap** | Switch between the dashboard and Forecast. The original publisher still selects Entry Check. The view stays selected until the next double tap or reset. |
| **Triple tap** | Refresh the selected view with the latest Home Assistant snapshot and a fresh local reading if Modulino Thermo is connected. This does not request new data from Home Assistant. |

The display ignores single taps and sequences of four or more taps.

## Set up the dashboard

1. **Wire the display.** Disconnect USB and confirm the Waveshare 5.65-inch (F) driver board supports 5 V before using these connections.

   | Module | VCC | GND | DIN | CLK | CS | DC | RST | BUSY |
   | --- | --- | --- | --- | --- | --- | --- | --- | --- |
   | Uno R4 WiFi | 5V | GND | D11 | D13 | D10 | D9 | D8 | D7 |

   With USB disconnected, daisy-chain [Modulino Thermo](https://docs.arduino.cc/resources/datasheets/ABX00103-datasheet.pdf) and [Modulino Movement](https://docs.arduino.cc/tutorials/modulino-movement/how-movement/) from the Uno's 3.3 V Qwiic connector (`Wire1`). Leave Thermo's address jumper at its factory setting. Mount Movement firmly to the frame and position Thermo where room air can circulate away from the Uno's heat. Either module works independently. The sketch uses the board's Wire library directly.

2. **Prepare the Arduino environment.** Install the Arduino UNO R4 Boards package and the GxEPD2, Adafruit GFX, Adafruit BusIO, ArduinoMqttClient, and ArduinoJson 7 libraries. The board package includes `Arduino_LED_Matrix`. Both the dashboard and the standalone display test use the [last 2 KiB of data flash](#refresh-history) exclusively. Check for other uses of that space before uploading.
3. **Configure Home Assistant.** Connect the MQTT integration to your broker and follow [the adaptive setup guide](home-assistant/adaptive-dashboard.md). For the original Front, Side, Back, Fridge, Plants and I Love Lamp layout, install [the original snapshot automation](home-assistant/eink-snapshot.yaml) instead. Use only one publisher. Map weather, tracker, sensor, lock and switch entity IDs to your installation. Keep the JSON keys used by [the decoder](firmware/HAeInk/Decode.h) unchanged.
4. **Configure the Uno.** Copy the entire [HAeInk sketch folder](firmware/HAeInk) to a private location outside the repository and any synced folders. Create `arduino_secrets.h` beside `HAeInk.ino` in that copy. Use the example below and adjust the port and TLS setting for your broker. Keep the header and compiled firmware private.

   ```cpp
   #define SECRET_SSID "your-wifi-name"
   #define SECRET_PASS "your-wifi-password"
   #define MQTT_HOST   "broker.example.com"
   #define MQTT_PORT   8883
   #define MQTT_USER   "dashboard"
   #define MQTT_PASS   "your-mqtt-password"
   #define MQTT_TLS    1  // 1 for TLS, 0 for plain TCP
   ```

5. **Upload and check the first frame.** Open the copied `HAeInk.ino` in the Arduino IDE, select **Arduino Uno R4 WiFi** and its port, then upload. Open the serial monitor at **115200 baud**. The Uno checks the sample age using NTP (`162.159.200.123`, UDP port 123). Look for clock synchronization, an MQTT subscription, and a `FRESH` timestamp.

## Reading the screen

**After a long power outage, the first verified snapshot can draw immediately.** The Uno uses network time and the saved panel sleep time to work out how much of the refresh interval remains. Without reliable timing, the waits start at boot. If no verified snapshot arrives, the previous image stays visible for three minutes before the automatic warning, unless you request an earlier redraw by tapping. A full update took about 19 seconds on the bench.

Both views use a black background with white badges. The top bar shows Sunday through Saturday, with a yellow underline below today. The [Home Assistant snapshot](home-assistant/README.md) supplies the next seven days of pickups. Bin icons replace the weekday letters on a black tile for trash or a blue tile for recycling. A split box means both.

With **Rules** enabled, the **Lab** tile shows **Idle** when OctoPrint connects to the 3D printer. During a print it shows the estimated time left, such as **1h 25m**. Lab returns when the printer disconnects. Use [eInk Settings](home-assistant/adaptive-dashboard.md) to move or test the badge.

The **Date** tile shows the local month and day, such as **Dec 18**. The frame temperature and battery voltage share the same font size beside the weekday boxes. The small circle fills clockwise from the top by one sixtieth for each minute past the hour in the Home Assistant snapshot. It is empty on the hour, a quarter full at :15 and half full at :30.

On the **HUZZAH32 and FeatherS3 Neo**, battery voltage appears in white above 3.50 V and red at or below it. At **3.40 V or lower**, the next permitted automatic refresh draws a single empty battery. The display ignores taps, new snapshots and daily redraws until a reading reaches **3.50 V or higher**. It then redraws with the latest data. Both automatic transitions respect the 180-second panel rest interval. A completed battery frame is remembered across resets.

Wi-Fi check-ins, MQTT diagnostics and local sensor sampling continue during the hold. The thresholds use the unrounded local voltage even when Home Assistant is offline. Invalid readings leave the hold unchanged and the voltage field blank. USB alone can produce a plausible charger voltage, so use battery sensing with a battery connected. The Uno and HUZZAH8266 lack battery sensing and skip this feature.

Chicago, Garage and the frame temperature in the header default to Celsius rounded to the nearest quarter degree. For example, 21.2°C displays as 21¼°, 21.5°C as 21½°, 21.8°C as 21¾° and 21.9°C as 22°. Exact ties round away from zero. The adaptive settings also offer Fahrenheit, half degrees and whole degrees. The six-hour frame graph still records tenths of a degree Celsius.

The display needs updated firmware to draw fractions. Update the [Home Assistant snapshot automation](home-assistant/eink-snapshot.yaml) to preserve decimal Fahrenheit readings from the outdoor and garage sensors. Either update can go first. Older snapshots still work, but the display cannot recover precision already lost to whole-degree Fahrenheit rounding.

A yellow bulb beside the garage temperature means the garage sensor measured more than 0 lx. The bulb stays hidden in darkness, when the reading is missing or unavailable, and when the snapshot is stale. Older v1 snapshots can omit `garage_lit`.

On the original layout, a red name means the door is open. The lock icon independently shows locked (green) or unlocked (red). Three orange dots mean the lock is moving, and a red warning triangle means it is jammed. A yellow bulb means the light is on. A `?` next to a door name marks an unavailable contact. A `?` in place of an icon marks an unavailable device reading. The panel keeps its last image even without power. Check Home Assistant directly for current states.

Entry Check counts confirmed locked deadbolts and shows each door contact separately. The graph stores the latest frame temperature in each 15-minute interval for six hours. It starts with one point after reset. Gaps indicate missing readings. Humidity is the current relative humidity at the frame.

### Connection warnings

Both views give way to a full-screen warning at the next permitted refresh.

| No WiFi | No Home Assistant |
| --- | --- |
| ![Crossed-out Wi-Fi symbol and No WiFi](images/no-wifi.png) | ![Crossed-out house and No Home Assistant with example IP and MAC addresses](images/no-home-assistant.png) |
| The board cannot join Wi-Fi, obtain an IP address or keep its connection during a check-in. Normal radio shutdown between check-ins does not trigger this warning. | Wi-Fi works, but the MQTT check-in fails, no verified snapshot arrives at startup, or the latest snapshot reaches 35 minutes old. The white strip shows the board's local IPv4 address and Wi-Fi MAC address. |

Home Assistant publishes through MQTT. If the broker keeps replaying an old snapshot, its original timestamp determines when the warning appears. A failed check-in can also indicate a broker, clock or TLS problem. Check the serial log for the cause.

The board retries in the background. Repeated failures alone do not redraw the same warning. A successful check-in with a fresh snapshot restores the selected view, even if the broker resends the same sample. Warnings and recovery respect the 180-second automatic refresh interval. An intentional away pause holds the current image, and the empty battery screen takes priority.

### Tap timing and feedback

**Double and triple taps can start a refresh 30 seconds after the panel goes to sleep.** Automatic updates wait at least 180 seconds. Both waits restart after every completed frame. The shorter manual interval is a deliberate exception to [Waveshare's recommendation of at least 180 seconds between refreshes](https://www.waveshare.com/wiki/5.65inch_e-Paper_Module_%28F%29_Manual).

After recognizing a double or triple tap, the Uno blinks the whole red LED matrix for one second. **Two slow blinks** mean the command was accepted immediately. **Five fast blinks** mean the panel cannot redraw yet. During the 30-second wait, the request stays queued and runs automatically. A display fault also gives the fast signal, but requires a reset before the panel can respond.

Multiple requests share one redraw with the latest data. Switching back to the displayed view cancels the view change immediately without canceling a triple tap or a pending automatic update. A new gesture restarts the blink pattern. Automatic updates leave the matrix dark. Knocks during a refresh or a blocking reconnect can be missed.

At 115200 baud, look for `Modulino Thermo ready`, `Modulino Movement ready`, and a selection or refresh message after a recognized gesture. Missing modules are retried automatically. For a rigid or heavily damped frame, adjust `threshold` in [Movement.h](firmware/HAeInk/Movement.h) in single steps. A lower value detects lighter knocks.

### Refresh history

The Uno reserves data flash addresses `0x40101800` through `0x40101FFF` (EEPROM offsets 6144–8191). Before drawing, it writes a start marker in one block. After a successful frame with a valid clock, it saves an upper bound on the UTC sleep time in Unix seconds and a CRC in the other block. Only the newest matching pair counts.

Before drawing while connected, the Uno tries to update a clock reading older than three minutes. The saved time allows for the full NTP query duration, whole-second rounding, up to 2% oscillator error and up to one second of server error per sync. An older sync can mean a longer wait after reset. For example, after 60 seconds off and another 20 seconds getting connected, a tap can redraw immediately. An automatic redraw waits about 100 more seconds plus the clock margin.

An interrupted frame, missing time or invalid record makes the next boot use the full waits of 30 and 180 seconds. Once the first frame finishes, both waits use the Uno's elapsed time.

The two blocks hold 128 paired records. At 96 frames a day, each block normally sees about **274 erases per year** (96 × 365 ÷ 128). Manual redraws and interrupted attempts add wear. The [Renesas RA4M1 datasheet, section 2.15.2](https://www.renesas.com/en/document/dst/ra4m1-group-datasheet#page=113) specifies 100,000 erase cycles per block.

The supplied display test erases the timestamp block once before drawing and keeps its three-minute waits. An unrelated sketch can leave an obsolete timestamp if it drives the same panel. After using such a sketch, leave the panel asleep for three minutes before restarting the dashboard. Erasing data flash during an upload also clears the history.

## Home Assistant diagnostics

With MQTT discovery enabled on the default `homeassistant` prefix, open **Settings → Devices & services → MQTT → Devices → eInk Dashboard**. The Uno registers **Frame temperature** and **Frame humidity** as measurements on the same device as the nine diagnostics below. The measurements update at each check-in and are unknown when Thermo is unavailable.

| Diagnostic | Reading |
| --- | --- |
| MCU temperature | Approximate RA4M1 die temperature, sent in °C and shown in your Home Assistant temperature unit. Self-heating makes this unsuitable for room temperature. |
| Wi-Fi signal | Signal strength at the Uno in dBm |
| Uptime | Seconds since reset, including time spent disconnected |
| Free memory | Current gap between stack and heap in bytes |
| Last display refresh | Time the most recent successful frame finished since boot, shown in local time |
| Refresh duration | Milliseconds spent in the panel refresh step of that frame, excluding drawing and sleep |
| Updates paused | On after the board receives a pause command. The panel holds its last image and the stale timer stops until a fresh snapshot arrives. |
| Data stale | Problem when the snapshot reaches 35 minutes old or no verified sample has arrived for 35 minutes after boot |
| Display fault | Problem when the display driver detects a failure or the Uno cannot safely mark the start of a frame in flash. Panel writes stop until reset, while diagnostics continue. |

The refresh readings start as unknown. The timestamp requires a synchronized clock. Data stale starts as unknown until the Uno can assess a snapshot or the 35-minute limit passes. A successful refresh can show a connection warning even while the cached sample is fresh.

The board uses its existing MQTT client ID (`eink-` plus 12 hex digits from its Wi-Fi MAC) as `<id>`. Allow it to subscribe to `eink/home/v1/snapshot` and publish at QoS 1 to these topics.

| Topic | Behavior |
| --- | --- |
| `homeassistant/device/<id>/config` | Retained device discovery at startup, after network failures and daily |
| `eink/home/v1/<id>/availability` | Retained `online` and an `offline` last will for broken connections |
| `eink/home/v1/<id>/diagnostics` | Live JSON at each check-in, including any refresh, status change or fault since the last window |

The Uno disconnects gracefully for intentional sleep. Home Assistant marks the entities unavailable on an offline message or after three missed check-in intervals (three minutes by default). Live readings are never retained. After Home Assistant restarts, allow until the next check-in for readings.

## Testing and troubleshooting

| Check | What to look for |
| --- | --- |
| [Display test](firmware/DisplayTest/DisplayTest.ino) | Three numbered color patterns without Wi-Fi or MQTT |
| [MQTT test](firmware/MqttTest/MqttTest.ino) | Retained and live snapshots over serial without refreshing the panel |
| [Dashboard](firmware/HAeInk/HAeInk.ino) | A fresh snapshot followed by 28 pages, a full refresh, and a sleep command |
| [Diagnostics test](tests/diagnostics.cpp) | Compile on a computer with C++17 and ArduinoJson 7's `src` include path to check discovery, startup, refresh, faults and timer rollover |
| [Modulino test](tests/modulino.cpp) | Compile with C++17 to check Thermo decoding, gesture timing, view selection, both refresh limits, reset recovery and temperature history |
| [Refresh history test](tests/refresh-history.cpp) | Check recovery from interrupted writes and invalid timestamps with simulated flash |
| [Tap feedback test](tests/tap-feedback.cpp) | Check both blink patterns, interruption by a second gesture, timer rollover and automatic clearing with a simulated LED matrix |

## License

[MIT](LICENSE) © 2026 James Lewis
