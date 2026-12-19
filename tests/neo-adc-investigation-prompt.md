# Investigate the FeatherS3 Neo’s intermittent 2.92 V battery reports

Act as the embedded firmware engineer for the HA eInk project in
`C:\Users\balde\Dropbox\Projects\HA eInk`. Follow `AGENTS.md` and use the
token-saving skill. Determine how the ESP32-S3 can report **2.92–2.93 V**
with the supply set to **4.20 V**. Find the smallest defensible fix, or
identify the measurement needed to choose one. A genuinely low battery
must still trigger protection.

Start with an offline investigation. You may run host tests and build
isolated diagnostic prototypes. Leave production behavior, hardware,
Home Assistant and the OTA queue unchanged. Obtain explicit approval
before any live bench work or firmware installation.

## Establish what happened

Read the local [validation report](../docs/measurements/2026-12-18-neo-battery-validation.md),
[paired measurements](../docs/measurements/2026-12-18-neo-battery-validation.csv)
and [MQTT log](../docs/measurements/2026-12-18-neo-battery-mqtt.csv) if present.
These files are outside Git. Use the following facts if they are missing.
All times are Central on December 18, 2026.

- Build 15 reported 2.92 V at 21:48 and 2.93 V at 21:50. Loaded Keithley
  readbacks averaged about 4.200 V in both windows. The windows were
  proxies for ADC timing. They cannot exclude brief dips or ground shifts.
- Build 16 tested 6 dB attenuation. At 4.19 V it reduced typical error
  from about −133 to −117 mV. Separate that bias, intermittent low values
  and null reports. Fitting an offset cannot explain all three.
- Build 17 restored the original ADC behavior. Home Assistant recorded a
  refresh at 23:32:04, 2.92 V at 23:32:10 and 4.06 V at 23:33:11 with
  continuous uptime. Telemetry expired at 23:36:11. The operator later
  found the ground clip disconnected. The time it loosened is unknown.
  There was no paired BAT measurement for this event.

## Trace the acquisition and decision paths

1. Identify the tested source revision and compare it with current HEAD.
   Trace `readBatteryVoltage()` in `firmware/HAeInk/HuzzahBattery.h` through
   `HAeInk.ino`, `DashboardState.h`, `Diagnostics.h` and `NeoOta.h`. Map the
   periodic, pre-draw, MQTT and OTA reads in execution order. Show which
   sample changes the low latch, reaches the panel, becomes rounded
   `battery_v`, or gates an update. Include deep-sleep restoration.
2. Inspect the installed Arduino-ESP32 3.3.11 variant and
   `cores/esp32/esp32-hal-adc.c`, then follow the matching ESP-IDF path.
   Verify GPIO2 mapping, pin ownership, ADC initialization after wake,
   resolution, global versus per-pin attenuation, calibration handle
   lifetime and error returns. Cite source lines and version-matched
   Espressif documentation. Check the Neo schematic and divider settling
   under repeated sampling, including probe loading.
3. Reproduce the acceptance logic in host tests. The 442 kΩ / 160 kΩ
   divider predicts about 1,116 mV at GPIO2 for 4.20 V BAT. A mean of
   776 mV converts to 2.92 V. Compare one low sample among 15 normal
   samples with 16 consistently low samples. Exercise the 1 ms spacing,
   early returns, zero/error paths, 300 mV spread limit referred to BAT,
   real sustained low voltage and recovery. Explain what can pass.

## Design the decisive test

Propose a minimal, compile-time diagnostic trace. Capture each attempted
sample, raw count and calibrated mV from the **same conversion**, driver
status, rejection reason, unrounded result and latch transitions. Separate
`analogRead()` and `analogReadMilliVolts()` calls take different samples.
Tag each burst with its caller, wake cause, time since wake, Wi-Fi state
and time since refresh. Buffer before reporting. Account for deep sleep
and the fact that USB power disables sleep in `HuzzahPower.h`.

Plan a synchronized capture of BAT and GPIO2 relative to board ground
after verifying the supply and sense connections. Compare quiet wakes,
Wi-Fi check-ins and the first two wakes after a refresh. State what
would distinguish a real supply dip, divider settling, an ADC or
calibration error, and stale or misattributed telemetry.

## Return a recommendation

Rank hypotheses with evidence for and against each. Give reproducible
test commands, results, remaining uncertainty and the next decisive step.
Evaluate any proposed patch against genuine undervoltage, invalid reads,
3.40 V hold, 3.50 V recovery, the configured OTA minimum and HUZZAH32
regressions. Do not suppress 2.92 V by value, substitute the last good
reading for a fresh power check, or relax protection thresholds.
