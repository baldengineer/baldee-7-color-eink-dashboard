# Home Assistant plan for the HUZZAH32

**Keep the single snapshot publisher.** The [HUZZAH32 firmware](../HUZZAH32.md) and Uno accept the same v1 JSON. Each board supplies its own [MQTT device discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery) and telemetry. No new automation, manual MQTT sensor definitions or Home Assistant restart should be needed.

## Starting point

A read-only check on December 16, 2026 found the enabled `automation.e_paper_dashboard_snapshot` publishing to `eink/home/v1/snapshot` at startup and every 15 minutes, retained at QoS 1. This matches [the repository automation](eink-snapshot.yaml). Its description mentions the Uno, but its data is independent of the board.

The existing MQTT device **eInk Dashboard** has ten enabled entities. A search for those IDs and the device ID found no explicit references in the searchable automations, scripts, scenes, helpers, integration settings or the two saved dashboard configurations. Private integration data, separate YAML and external clients may contain additional references. Leave the Uno device and its history intact.

## 1. Bring up the Feather alongside the Uno

1. Keep MQTT discovery enabled with prefix `homeassistant`. If the broker restricts topics or client IDs, allow the Feather's connection and the access below. Use its own credentials where practical.
2. Use the Feather's station MAC, formatted as twelve lowercase hex digits without separators, to identify its client ID `eink-<mac>`. Each controller gets a separate ID. Never copy the Uno's identifier to the Feather.
3. Start with 60-second check-ins. Test with separate panels, or follow the [panel handoff procedure](../HUZZAH32.md#wire-with-power-disconnected) when moving one panel.

| Topic | Access from Feather | Retain |
| --- | --- | --- |
| `eink/home/v1/snapshot` | Subscribe, QoS 1 | Publisher retains |
| `homeassistant/device/eink-<mac>/config` | Publish, QoS 1 | Yes |
| `eink/home/v1/eink-<mac>/availability` | Publish online and register offline will, QoS 1 | Yes |
| `eink/home/v1/eink-<mac>/diagnostics` | Publish, QoS 1 | No |

## 2. Verify discovery and decide what to display

Find **eInk Dashboard HUZZAH32** under **Settings → Devices & services → MQTT → Devices**. Confirm the model is **Adafruit HUZZAH32 ESP32 Feather** and the Uno remains a separate device. Expect **15 sensors and four binary sensors** on the Feather. Use the actual entity IDs assigned by Home Assistant. Match them by the `eink-<mac>_<key>` unique IDs from [Diagnostics.h](../firmware/HAeInk/Diagnostics.h).

| Existing Uno entity | Feather key | Action |
| --- | --- | --- |
| `sensor.eink_dashboard_frame_temperature` | `ambient_c` | Compare local °C with Thermo attached |
| `sensor.eink_dashboard_frame_humidity` | `humidity` | Compare local relative humidity |
| — | `battery_v` | Feather only. Check **Battery voltage** in volts against a meter across BAT and GND during check-in |
| `sensor.eink_dashboard_wi_fi_signal` | `rssi` | Check reception in the intended location |
| `sensor.eink_dashboard_uptime` | `uptime_s` | Should increase across deep and light sleep |
| — | `reset_reason` | ESP32 Feathers only. Check **Reset reason** after a restart. A normal timer or tap wake preserves the previous value. |
| `sensor.eink_dashboard_free_memory` | `free_bytes` | Label as Free heap. Establish a new baseline before setting thresholds |
| `sensor.eink_dashboard_last_display_refresh` | `last_refresh` | Check after a successful frame and the next check-in |
| `sensor.eink_dashboard_refresh_duration` | `refresh_ms` | Compare the panel refresh step in milliseconds |
| `binary_sensor.eink_dashboard_data_stale` | `stale` | Check the 35-minute freshness limit |
| `binary_sensor.eink_dashboard_display_fault` | `fault` | Confirm OFF after a healthy refresh |
| `sensor.eink_dashboard_mcu_temperature` | — | Uno only. The original ESP32 build omits die temperature |

For an upgrade from the nine-entity Feather build, verify the next retained discovery message adds `eink-<mac>_battery_v` to the same device. Expect `device_class: voltage`, `unit_of_measurement: V`, `state_class: measurement` and `entity_category: diagnostic`. The existing diagnostics topic carries the reading. No additional broker topic is needed. The [onboard divider](../HUZZAH32.md#battery-voltage) measures VBAT at check-in. Ignore USB-only readings with no battery attached because the input can float. The sensor provides neither charge percentage nor charging status.

Absent Thermo readings and initial refresh metrics can be unknown. The first snapshot can draw after the first network session ends. Allow another session for the new refresh information to arrive.

### Tap diagnostics

Both ESP32 Feathers report the following seven entities through the existing MQTT diagnostics topic. The counters survive deep sleep and start over on a cold boot, manual reset or failed session restore. Check the change in each value between reports. A tap does not start Wi-Fi.

| Entity | MQTT key | What it measures |
| --- | --- | --- |
| INT1 wakes | `int1_wakes` | Deep-sleep resumes attributed to EXT0. Taps while awake or in light sleep do not increment it. |
| Detected taps | `taps` | Individual single-tap flags read during normal monitoring, before debounce and grouping. |
| Tap read errors | `tap_read_errors` | Each failed I²C transfer when reading `TAP_SRC`, including retries. |
| Tap read recoveries | `tap_read_recoveries` | Reads that succeeded on the second or third attempt. |
| Tap retries exhausted | `tap_read_failures` | Reads where all three attempts failed. The firmware drops the sensor address and schedules a probe in 30 seconds. |
| Movement mode | `movement_mode` | `interrupt`, `polling` or `missing` at check-in. |
| INT1 high | `int1_high` | Pin level at check-in. A brief pulse can pass between reports. Unknown if the pin is disabled. |

After a timer or INT1 wake from deep sleep, the firmware initializes I²C and waits 5 ms before the first sensor read. This pause leaves the read counters unchanged.

On both ESP32 Feathers, the firmware retries a failed transfer after 2 ms and again after 5 ms. During setup it checks each candidate address for the expected `WHO_AM_I` value before writing, then retries individual configuration writes as needed. If setup fails, Movement stays `missing` until a later probe succeeds. The next probe is due after 30 seconds.

The tap read counters cover only `TAP_SRC` transfers, including the initial latch clear during setup. A successful read clears the latch, so even a valid zero ends the retry sequence. Address probes and configuration writes do not increment those counters.

For a battery test, wait until the frame is idle, then tap once. A rise in both **INT1 wakes** and **Detected taps** shows a deep wake and a tap read during the interval. A rise in **Tap read recoveries** shows that retries helped. A single tap leaves the LED and screen unchanged.

## 3. Check reporting and deployment timing

- Confirm the two clients can connect without evicting each other. A retained duplicate should leave the panel asleep. Verify a later quarter-hour publication produces a new frame.
- Test a triple tap between network windows. Movement's INT1 wakes the Feather from [deep sleep](../HUZZAH32.md#sleep-and-persistence) and the dashboard refreshes using cached data. Check that uptime continues and the next scheduled diagnostics message reflects any completed redraw. At 900 seconds, verify minute-by-minute local Thermo wakes leave the MQTT schedule intact. Neither wake source requires a Home Assistant automation.
- Intentional disconnect leaves retained availability online. With the Feather powered off, check that its [sensors](https://www.home-assistant.io/integrations/sensor.mqtt/) and [binary sensors](https://www.home-assistant.io/integrations/binary_sensor.mqtt/) expire after three missed intervals and recover on reconnect. The Uno should remain independent. Expiry tracks loss of diagnostics, while Data stale tracks the age of the shared snapshot.
- After bench testing, set only the Feather's check-in period to 900 seconds if desired. Confirm discovery updates `expire_after` from 180 to 2700 seconds. Keep the publisher at 15 minutes. After a Home Assistant restart the next check-in restores live readings.

## 4. Keep both or roll back

Keep both sets of measurements separate when both boards run. For a permanent switch, recheck consumers, note the original references, and change only the intended cards, alerts or helpers to the verified Feather IDs. Review UI groups, Min/Max options and external tools separately. Reopen each changed consumer and verify its readings. Preserve any deliberate Uno references.

To roll back to the Uno, restore the saved references, remove any Feather-only battery references added during evaluation and power down the Feather. Return the panel to the Uno after the [rest interval](../HUZZAH32.md#wire-with-power-disconnected). Check that the Uno's diagnostics and intended cards update again. Leave both discovery records in place during evaluation. There is no snapshot automation change to undo.

If only the extra INT1 wire is impractical, the [Qwiic-only build](../HUZZAH32.md#build-a-private-copy) keeps the same ten Feather entities. Returning to the earlier nine-entity firmware instead removes battery reporting. Restore any consumers of `battery_v` to their previous configuration first, then verify the older firmware republishes discovery under the same MAC.
