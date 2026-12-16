# BaldEE 7-Color eInk Dashboard

A USB-powered Arduino Uno R4 WiFi displays Home Assistant data on a 5.65-inch Waveshare seven-color e-paper module. One screen shows current weather, today's and tomorrow's highs and lows, room temperatures and humidity, and separate door and deadbolt states.

Home Assistant publishes a JSON snapshot at startup and every 15 minutes. The MQTT broker retains the latest snapshot on `eink/home/v1/snapshot` at QoS 1, so the Uno can catch up after reconnecting. The Uno draws the image in 28 strips of 16 rows, refreshes the panel once, then puts the panel to sleep while staying connected to Wi-Fi.

## Set up the dashboard

1. **Wire the display.** Disconnect USB and confirm the Waveshare 5.65-inch (F) driver board supports 5 V before using these connections.

   | Module | VCC | GND | DIN | CLK | CS | DC | RST | BUSY |
   | --- | --- | --- | --- | --- | --- | --- | --- | --- |
   | Uno R4 WiFi | 5V | GND | D11 | D13 | D10 | D9 | D8 | D7 |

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

The header shows when Home Assistant sampled the data. Once the sample is 35 minutes old, the next refresh marks it `STALE` and hides the entry states. The panel keeps its last image even without power. Check Home Assistant directly for current door and lock states.

## Testing and troubleshooting

| Check | What to look for |
| --- | --- |
| [Display test](firmware/DisplayTest/DisplayTest.ino) | Three numbered color patterns without Wi-Fi or MQTT |
| [MQTT test](firmware/MqttTest/MqttTest.ino) | Retained and live snapshots over serial without refreshing the panel |
| [Dashboard](firmware/HAeInk/HAeInk.ino) | A fresh snapshot followed by 28 pages, a full refresh, and a sleep command |

## License

[MIT](LICENSE) © 2026 James Lewis
