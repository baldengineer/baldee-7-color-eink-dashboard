# Configure the eInk frame

Open **eInk → Settings** in Home Assistant. The left side of the physical middle row is slot 1. Read across to slot 3, then across the bottom row from 4 to 6. The pickup strip, weather icon, Chicago temperature and garage temperature stay in place.

1. Choose a tile for each slot. Its **Rules** switch follows that position. Select **Today** or **Tomorrow** for a fixed forecast.
2. Open **Rules** to choose the conditions, history length and monitored batteries. Changes persist across Home Assistant restarts.
3. Wait for the next publication or tap **Publish now**. Compare **Last publication** and its six reasons with **Last refresh** from the board. Publication only updates the retained message. The frame checks in separately and respects its 180-second automatic rest period.

**Temporary test** overrides a single slot for ten minutes. Choose a slot and a tile, then press **Start test**. **TEST SAMPLE** identifies simulated precipitation, a dishwasher ETA or printer time remaining when no real event is available. No appliance is operated. **End test** restores normal rules immediately at the publisher. The physical display may lag behind. Tests obey the selected presence policy and apply to every subscriber on the same topic.

## What changes

| Selection | Behavior with rules enabled |
| --- | --- |
| Date | The default for slot 1 shows the local month and day, such as **Dec 18**, above **Today**. It follows the snapshot date even after sunset. |
| Forecast | Today's high and low change to tomorrow's after sunset. At local midnight the forecast returns to today. |
| Sun | The next sunrise or sunset yields to the first qualifying hourly rain or snow window. Times are local. A following day's window includes the weekday. |
| Garage | Humidity gives way to the graph at or below the entry temperature. It returns at the upper threshold. Set the return threshold higher than the entry threshold. |
| Kitchen | A running dishwasher shows its ETA if available and enabled. A confirmed finish remains visible for the selected duration. |
| Plants | Time at or above the lux threshold since local midnight. The bar shows progress to the daily goal. A zero goal hides the bar. |
| Lab | Temperature and relative humidity give way to **3D Printer** when OctoPrint connects to the printer. Turn off the slot's **Rules** to keep Lab visible. |
| Printer | Places the badge in this slot and leaves other Lab tiles alone. When the printer disconnects, this slot shows Lab. |

The printer badge shows **Idle** when ready and **Printing** until OctoPrint has a future finish estimate. **Print time left** shows the remaining duration rounded up to the next minute, such as **1h 25m**. A paused job or error replaces the estimate with **Paused** or **Error**. With the printer offline, a temporary **Printer** test shows a sample of **1h 25m**.

On badges that pair temperature with humidity, the blue drop shows the nearest fill level. It is empty at 0–12% RH, a quarter full at 13–49%, three quarters full at 50–87% and full at 88–100%. A `?` means the reading is unavailable. The standalone **Garage RH** tile still shows the percentage.

**Garage graph** pins the graph. The frame stores one point per 15-minute bucket, up to six hours. History starts empty after a cold boot. Empty buckets remain gaps, including at a 30-minute publication interval. **Precipitation** and **Dishwasher** return to Sun and Kitchen when there is no active event. **Blank** leaves a slot empty.

The minimum precipitation chance applies to forecasts with a numeric percentage. **Allow forecasts without a percentage** also accepts an explicit rain or snow condition from services such as Met.no. The preview then says *forecast*. An amount of precipitation is never interpreted as a percentage.

The footer shows the lowest monitored battery at or below the low threshold and a count of additional warnings. The critical threshold is capped at the low threshold. Missing readings are skipped. This footer is separate from the frame's own battery protection. An OTA update takes precedence.

The normal publication interval is 15 minutes. The selectable 5, 10, 15 and 30 minute intervals align to the clock. Printer state changes and the first finish estimate trigger a publication. During a print, Home Assistant updates the estimate every five minutes. The away policy, Wi-Fi polling, panel rest time and 35-minute stale limit still apply. At 30 minutes, a missed update can trip the stale warning. Turning off **Pause while away** permits publication even without a location fix.

The frame has one six-tile dashboard. A double tap has no effect. A triple tap refreshes the dashboard using the latest cached snapshot.

## Upgrade an existing adaptive display

Install the updated firmware to disable screen switching. If your display already shows the printer countdown, the existing [publisher](eink-adaptive.yaml) and tile settings can stay in place. Refresh the [Settings view](eink-settings-view.yaml) for the current tap instructions.

For older installations, update all adaptive displays before updating the publisher. Earlier firmware rejects unfamiliar tile codes, including the automatic printer override. Add **Printer** and **Date** to the six slot dropdowns and the test tile dropdown if missing. Keep **Lab** with **Rules** on for the automatic badge, then press **Publish now**.

## Install on another system

These files use the native Home Assistant UI and were tested with Core 2026.12.2. Map the weather, tracker, kitchen, dishwasher, garage, lab, batteries and Neo diagnostics to the target installation. Replace the `lab_octoprint_` prefix in the triggers, cadence condition and template with your OctoPrint device's prefix. Use a broker with access restricted to trusted clients. Full snapshots retain the original entry and lamp fields for older firmware, even though the adaptive layout omits them.

1. Save the current dashboard configuration and the existing publisher's complete definition and entity ID. Keep a recovery image and the board-specific private headers outside the repository.
2. Create the Settings → Devices & services → Helpers entries described in [the manifest](eink-helpers.yaml). For example, create `input_select.eink_slot_1` with the listed options. Apply each default once using the UI. The manifest describes helpers and their initial setup, and cannot be pasted into configuration.yaml. Create the two helper flows in order. The History Stats helper needs Recorder history for `binary_sensor.eink_bright_light` and counts only observations since that helper was installed.
3. Save [the finish recorder](eink-wash-finished.yaml) and [display controls](eink-controls.yaml) as separate automations. Point the latter at the existing publisher. Install [the adaptive publisher](eink-adaptive.yaml) in the existing publisher's YAML editor. Keep its entity ID. Never run both publishers on the retained topic.
4. Append the two entries in [the view list](eink-settings-view.yaml) under the dashboard's `views`. Adjust the two navigation links if the dashboard path differs from `dashboard-eink`. Update the existing Display view's Markdown header with [the presence template](eink-display-header.jinja).
5. Install the updated [shared firmware](../firmware/HAeInk) using the target board's build guide. Publish and check for **View adaptive dashboard**, a fresh frame, 28 strips, saved panel history and an advancing last refresh. A startup or recovery wait is normal. Test one tile and end the test.

For rollback, end any test, disable the two extra automations, and replace the publisher with the saved automation or the [original publisher](eink-snapshot.yaml). Run its actions once. The new firmware accepts an original v1 packet and renders the original layout. Restore the saved dashboard and, if necessary, the correct private USB image. Remove only unused eInk helpers after checking their consumers.
