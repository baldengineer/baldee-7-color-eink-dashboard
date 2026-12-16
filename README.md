# BaldEE 7-Color eInk Dashboard

A USB-powered Arduino Uno R4 WiFi displays Home Assistant data on a 5.65-inch Waveshare seven-color e-paper module. The dashboard shows weather, room readings, and separate door and deadbolt states. Optional Modulino sensors add local temperature and humidity, a temperature graph, and knock controls for switching views and refreshing.

Home Assistant publishes a JSON snapshot at startup and every 15 minutes. The MQTT broker retains the latest snapshot on `eink/home/v1/snapshot` at QoS 1, so the Uno can catch up after reconnecting. The Uno draws the image in 28 strips of 16 rows, refreshes the panel once, then puts the panel to sleep while staying connected to Wi-Fi.

## Set up the dashboard

1. **Wire the display.** Disconnect USB and confirm the Waveshare 5.65-inch (F) driver board supports 5 V before using these connections.

   | Module | VCC | GND | DIN | CLK | CS | DC | RST | BUSY |
   | --- | --- | --- | --- | --- | --- | --- | --- | --- |
   | Uno R4 WiFi | 5V | GND | D11 | D13 | D10 | D9 | D8 | D7 |

   With USB disconnected, daisy-chain [Modulino Thermo](https://docs.arduino.cc/resources/datasheets/ABX00103-datasheet.pdf) and [Modulino Movement](https://docs.arduino.cc/tutorials/modulino-movement/how-movement/) from the Uno's 3.3 V Qwiic connector (`Wire1`). Leave Thermo's address jumper at its factory setting. Mount Movement firmly to the frame and position Thermo where room air can circulate away from the Uno's heat. Either module works independently. The sketch uses the board's Wire library directly.

2. **Prepare the Arduino environment.** Install the Arduino UNO R4 Boards package and the GxEPD2, Adafruit GFX, Adafruit BusIO, ArduinoMqttClient, and ArduinoJson 7 libraries.
3. **Configure Home Assistant.** Connect the MQTT integration to your broker. Paste [the snapshot automation](home-assistant/eink-snapshot.yaml) into the YAML editor for a single automation. Replace both occurrences of `weather.home` and the sensor and lock entity IDs with yours. Keep the JSON keys used by [the decoder](firmware/HAeInk/Decode.h) unchanged. To rename rooms or entries on screen, edit [Dashboard.h](firmware/HAeInk/Dashboard.h). Save the automation and run its actions once to publish the first snapshot.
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

**The first refresh takes at least three minutes to start.** This delay also applies after reset. A full update took about 19 seconds on the bench. If the Uno has no verified snapshot, it displays `WAITING FOR DATA`.

The blue temperature between the date and time is the Thermo reading at the frame. The date and time come from the Home Assistant snapshot. Once that sample is 35 minutes old, the next refresh marks it `STALE` and hides the entry states in both views. The panel keeps its last image even without power. Check Home Assistant directly for current door and lock states.

### Knock controls

Tap the frame away from the glass. Space knocks about a quarter-second apart, then pause for half a second.

| Gesture | Result |
| --- | --- |
| Double tap | Switch between the dashboard and Entry Check. The selection lasts until the next double tap or reset. |
| Triple tap | Redraw the selected view with a new Thermo reading and the latest received Home Assistant snapshot. This does not trigger a new Home Assistant sample. |

Entry Check counts confirmed locked deadbolts and shows the front and side door contacts separately. The back door has no contact. The graph stores the latest frame temperature in each 15-minute interval for six hours. It starts with one point after reset. Gaps indicate missing readings. Humidity is the current relative humidity at the frame.

Requests during the [panel's three-minute rest interval](https://www.waveshare.com/wiki/5.65inch_e-Paper_Module_%28F%29_Manual) wait until the next allowed refresh. Multiple requests share one redraw. Knocks during an active refresh or a blocking network reconnect can be missed. The controls only change the display.

At 115200 baud, look for `Modulino Thermo ready`, `Modulino Movement ready`, and a selection or refresh message after a recognized gesture. Missing modules are retried automatically. For a rigid or heavily damped frame, adjust `threshold` in [Movement.h](firmware/HAeInk/Movement.h) in single steps. A lower value detects lighter knocks.

## Home Assistant diagnostics

With MQTT discovery enabled on the default `homeassistant` prefix, open **Settings → Devices & services → MQTT → Devices → eInk Dashboard**. The Uno registers **Frame temperature** and **Frame humidity** as measurements on the same device as the eight diagnostics below. The measurements update about once a minute and are unknown when Thermo is unavailable. No extra YAML or changes to the snapshot automation are needed.

| Diagnostic | Reading |
| --- | --- |
| MCU temperature | Approximate RA4M1 die temperature, sent in °C and shown in your Home Assistant temperature unit. Self-heating makes this unsuitable for room temperature. |
| Wi-Fi signal | Signal strength at the Uno in dBm |
| Uptime | Seconds since reset, including time spent disconnected |
| Free memory | Current gap between stack and heap in bytes |
| Last display refresh | Time the most recent successful frame finished since boot, shown in local time |
| Refresh duration | Milliseconds spent in the panel refresh step of that frame, excluding drawing and sleep |
| Data stale | Problem when the snapshot reaches 35 minutes old or no verified sample has arrived for 35 minutes after boot |
| Display fault | Problem when the display driver detects a failure. Panel writes stop until reset, while diagnostics continue. |

The refresh readings start as unknown. The timestamp requires a synchronized clock. Data stale starts as unknown until the Uno can assess a snapshot or the 35-minute limit passes. A successful refresh can show a stale or waiting screen, so check both the timestamp and Data stale.

The board uses its existing MQTT client ID (`eink-` plus 12 hex digits from its Wi-Fi MAC) as `<id>`. Allow it to subscribe to `eink/home/v1/snapshot` and publish at QoS 1 to these topics.

| Topic | Behavior |
| --- | --- |
| `homeassistant/device/<id>/config` | Retained device discovery on every connection |
| `eink/home/v1/<id>/availability` | Retained `online` and an `offline` last will for broken connections |
| `eink/home/v1/<id>/diagnostics` | Live JSON on connection, once per minute, and on refresh, data status change or fault |

Home Assistant marks the entities unavailable on an offline message or after three minutes without telemetry. Live readings are never retained. After Home Assistant restarts, allow a minute for the next heartbeat.

## Testing and troubleshooting

| Check | What to look for |
| --- | --- |
| [Display test](firmware/DisplayTest/DisplayTest.ino) | Three numbered color patterns without Wi-Fi or MQTT |
| [MQTT test](firmware/MqttTest/MqttTest.ino) | Retained and live snapshots over serial without refreshing the panel |
| [Dashboard](firmware/HAeInk/HAeInk.ino) | A fresh snapshot followed by 28 pages, a full refresh, and a sleep command |
| [Diagnostics test](tests/diagnostics.cpp) | Compile on a computer with C++17 and ArduinoJson 7's `src` include path to check discovery, startup, refresh, faults and timer rollover |
| [Modulino test](tests/modulino.cpp) | Compile with C++17 to check Thermo decoding, gesture timing, view selection, refresh limits, and temperature history |

## License

[MIT](LICENSE) © 2026 James Lewis
