# Dashboard power budget and bench procedure

**No new electrical measurements.** The reported idle current is about 100 mA. Confirm the measurement point before comparing results. The estimates below use the USB input to the Uno, including both Modulinos and the display. The battery sees a different current.

## What sets the idle floor

The [Uno R4 WiFi schematic, sheet 1](https://docs.arduino.cc/resources/schematics/ABX00087-schematics.pdf#page=1) shows VUSB feeding the 5 V rail through a Schottky diode. The ISL854102 buck serves VIN. The SGM2205 linear regulator draws roughly one input mA per mA consumed at 3.3 V. At 4.9 V in and 60 mA out it dissipates about 96 mW. Adding that loss again to the current sum would double-count it.

| Contributor | Estimate and control |
| --- | --- |
| ESP32-S3 and USB | The [0.4.1 bridge](https://github.com/arduino/uno-r4-wifi-usb-bridge/blob/0.4.1/UNOR4USBBridge/UNOR4USBBridge.ino) continues servicing serial and AT commands. At 240 MHz, [Espressif tables 6-4 and 6-6](https://documentation.espressif.com/esp32-s3-mini-1_mini-1u_datasheet_en.pdf#page=29) give 32.9–47.6 mA with both cores idle in WAITI, 51.2–65.9 mA with one core doing 32-bit accesses and 66.2–81.3 mA with both working. These are typical modem-sleep examples with peripheral clocks off/on. The bridge workload in mode 0 is unknown. Active Wi-Fi peaks reach 95–97 mA RX and 285–355 mA TX for the module. |
| RA4M1 | At 48 MHz [Renesas table 2.11](https://www.renesas.com/en/document/dst/ra4m1-group-datasheet#page=44) gives 8.3–18.5 mA for a flash loop and 3.3–13.4 mA in Sleep with peripheral clocks off/on. The 1 ms timebase and periodic Qwiic reads still cost energy. Stopping the blank matrix eliminates 10,000 scan interrupts per second. |
| Indicators | Assuming 4.9 V after the diode and about 2.1 V across each [green LED](https://docs.broadcom.com/doc/AV02-0551EN#page=7), DL3 draws about 8.5 mA through 330 Ω. The V0.3 [Movement](https://docs.arduino.cc/resources/schematics/ABX00101-schematics.pdf) and [Thermo](https://docs.arduino.cc/resources/schematics/ABX00103-schematics.pdf) power LEDs add about 1.2 mA each through 1 kΩ at 3.3 V. Check fitted revisions. TX, RX, SCK and feedback LEDs depend on activity. |
| Sensors | The [LSM6DSOX accelerometer](https://docs.arduino.cc/resources/datasheets/ABX00101-datasheet.pdf#page=6) uses about 0.17 mA with the gyro off. Single-shot Thermo readings should average microamps at minute intervals. See [GXHT30](https://www.galaxy-cas.com/en/prodetail.html?id=355) and [HS3003](https://www.renesas.com/en/products/hs3003) for sensor-only figures. |
| Panel | [Waveshare](https://www.waveshare.com/wiki/5.65inch_e-Paper_Module_%28F%29_Manual) quotes 50 mW typical during refresh and under 0.01 µA standby. Measure the hibernating module's VCC branch separately. The regulator, level shifters and board leakage can exceed the panel figure. |

Adding the sleeping RA4M1, three power LEDs, accelerometer and bridge yields **about 47–72 mA in the optimistic WAITI case**, 66–90 mA with one active core or 81–106 mA with two. These are approximate subtotals before wakeups, board leakage and driver standby. Expect tens of mA even with the radio off. A much lower floor requires hardware changes such as a sleep-capable radio with a separate programming path, switchable indicators and a low-quiescent-current supply matched to the loads.

## Worked 15-minute example

Assume **75 mA idle** at 5.2 V, roughly 56 mA for the bridge, 6 mA for the RA4M1, 11 mA for indicators and sensors and 2 mA for other loads. The [AT handler](https://github.com/arduino/uno-r4-wifi-usb-bridge/blob/0.4.1/UNOR4USBBridge/at_handler.cpp) delays one tick while the USB loop keeps running, so this example uses the one-active-core range. Count one new retained sample and one frame in 900 seconds, no failures or taps. Replace these hypothetical currents and network times with trace integrals. Only the frame timings come from the project's December 15–16 bench logs.

| Phase | Time | Mean USB current | Energy | Above idle |
| --- | ---: | ---: | ---: | ---: |
| Wi-Fi join through IP assignment | 3 s | 150 mA | 2.34 J | 1.17 J |
| NTP, MQTT and shutdown | 1 s | 150 mA | 0.78 J | 0.39 J |
| Complete frame through hibernation | 19.2 s | 95 mA | 9.48 J | 2.00 J |

The panel alone would use about 0.57 J at 50 mW over 11.4 s of BUSY, already included in the frame estimate. For N four-second windows, mean USB mA = 75 + (N × 75 × 4 + 20 × 19.2) / 900.

| Check-in interval | Windows | Mean USB current | Mean battery current | Hours per 1,000 mAh |
| --- | ---: | ---: | ---: | ---: |
| 60 s bench default | 15 | 80.4 mA | 130.6 mA | 7.7 |
| 900 s deployment | 1 | 75.8 mA | 123.3 mA | 8.1 |

For the [PowerBoost 500C](https://learn.adafruit.com/adafruit-powerboost-500-plus-charger/overview), assume 3.7 V nominal, 90% incremental conversion efficiency and 5 mA enabled overhead including its LED. Battery mA ≈ USB mA × 5.2 / (3.7 × 0.90) + 5. Omit the 5 mA term when using measured end-to-end efficiency. Divide usable mAh by battery mA. Battery voltage, cutoff, temperature and boost efficiency under bursts affect real runtime.

At one-minute intervals the example spends 5 mA on reconnects above idle. If staying associated costs less than that, reconnecting **increases** average current. A 12 s window at the same current would cost 15 mA above idle. Compare complete traces before choosing a deployment interval.

## Measurement sequence

1. Log voltage and current together at the PowerBoost output before the Uno USB input. Repeat at the LiPo lead with charging disconnected. Use a single power path, keep USB data state constant and check for voltage sag and clipped TX peaks. Use a low-burden integrating monitor or a shunt and scope. Capture short bursts at ≥100 kS/s and integrate or average before decimating long logs.
2. Use the [private build procedure](README.md#set-up-the-dashboard) and [PowerConfig.h](firmware/HAeInk/PowerConfig.h). Record firmware, supply, RSSI, TLS, access point and module revisions. After startup, compare repeated quiet intervals between check-ins with the panel asleep and no gestures. First measure the original firmware at `81f38de`. Use row A as a matching control for the new code. Set `HA_EINK_ALWAYS_AWAKE=0` and explicitly override the three switches below, shown without the `HA_EINK_` prefix.

| Run | CONTINUOUS_SCAN | SLEEP_CPU | WINDOWED_WIFI | Compare |
| --- | ---: | ---: | ---: | --- |
| A | 1 | 0 | 0 | Always awake, connected, scanning |
| B | 0 | 0 | 0 | A → B isolates the blank scanner |
| C | 0 | 1 | 0 | B → C isolates RA4M1 Sleep while connected |
| D | 0 | 0 | 1 | B → D measures radio shutdown and reduced network polling with the RA4M1 awake |
| E | 0 | 1 | 1 | Both savings enabled, ESP bridge still executing |

3. Verify mode 0 readback and successful subsequent joins in D and E. Check for an actual current plateau change. Reject runs with a sleep initialization failure. Correlate the trace with timestamped serial output or passive probes on UART and BUSY. USB host attachment can change the result, so repeat E on battery alone.
4. Capture at least three full 900 s periods in C and E, including a refresh. Repeat E with `HA_EINK_UPDATE_SECONDS` at 60 and 900. Include all wakeups, diagnostics and retries. Repeat under weak Wi-Fi or broker loss. Record quiet mean, active means, peaks, join and window durations, frame time, event energy and full-cycle average. Integrate V × I × Δt in SI units for joules and divide summed I × Δt by total time for mean current. Subtract the same duration of idle energy to isolate each event's added cost. Use measured battery charge per cycle for the final runtime estimate.
