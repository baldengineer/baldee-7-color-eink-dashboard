# Home Assistant and the eInk display

Use [Settings and Rules](adaptive-dashboard.md) for the six configurable tiles, temporary tests and battery footer. The [implementation plan](adaptive-dashboard-plan.md) covers the v1 extension and commissioning checks.

## Presence and display updates

The [adaptive publisher](eink-adaptive.yaml) and [original publisher](eink-snapshot.yaml) use the Home Assistant Companion App on James's iPhone. For another installation, replace every `device_tracker.cmiyc` with the phone's Mobile App tracker. Give the app background location access and a connection to Home Assistant away from Wi-Fi. Use the defaults below for presence-based updates. The adaptive dashboard can also keep publishing while away.

| Phone location | What Home Assistant retains on `eink/home/v1/snapshot` | Default Neo check-in |
| --- | --- | --- |
| Home | Full snapshot on arrival and every 15 minutes | Every minute |
| Outside Home | A pause command on departure and every 15 minutes | Every 15 minutes |
| Unknown or unavailable | Previous message unchanged until tracking recovers | Previous interval |

Startup and tracker recovery also recheck the zone. A retained pause contains only `{"v":1,"ts":1797566400,"paused":true}` with the current Unix timestamp. No name, coordinates, or home readings travel in this command. All boards on this topic receive the same instruction. Older firmware rejects it and can still draw a stale screen.

The Neo applies each change at its next check-in. **Updates paused** confirms the board received the hold. The image can show old readings throughout the pause. Taps, connection warnings, daily refreshes and OTA installations wait. The low-battery icon can still appear. After arrival the next fresh snapshot resumes normal operation, subject to the panel rest interval. Home Assistant's **eInk** dashboard shows the phone's presence and whether the board has caught up. **Live data** continues to show current readings.

Use the [Display header](eink-display-header.jinja) as the content of the **eInk** dashboard's Markdown header card. It reads the phone's Home membership and the Neo's **Updates paused** sensor separately. A pending change means the two disagree. It never displays GPS coordinates.

## Chicago cart reminders

Home Assistant supplies the dashboard's weekday row. The panel shows
white badges on black. A yellow underline identifies today, even on a
pickup day. [Connection warnings](../README.md#connection-warnings) replace the dashboard, including the weekday row and footer.

The [Chicago residential collection page](https://www.chicago.gov/city/en/sites/chicago-recycles/home/residential-recycling.html)
uses Recycle Coach. Get the exact address match once and keep only the service
zone in Home Assistant. The [zone lookup guide](https://github.com/mampfes/hacs_waste_collection_schedule/blob/master/doc/source/recyclecoach_com.md)
describes the combination of zone IDs. Chicago uses project `3003` and district
`CHICAGO`. Addresses on the same street can have different collection dates.

### Set up a new installation

1. Under **Settings → Devices & services**, add [Scrape](https://www.home-assistant.io/integrations/scrape/).
   Use GET with certificate verification. Substitute your combined zone ID
   for `ZONE_ID` in the resource URL below.

   ```text
   https://us-web.apigw.recyclecoach.com/zone-setup/zone/schedules?project_id=3003&district_id=CHICAGO&zone_id=ZONE_ID
   ```

2. Add a sensor named **Chicago cart pickups**. Use the CSS selector `body`,
   index `0`, and the [value template](chicago-cart-pickups.jinja). Confirm
   its entity ID is `sensor.chicago_cart_pickups`. The HTML parser wraps the
   JSON text in a body element. The template reads it through `value_json`.
3. Install [Refresh Chicago cart pickups](refresh-cart-pickups.yaml) as a
   separate automation. Disable **Enable polling for changes** on this Scrape
   entry. It fetches on setup and the automation refreshes it at 03:10 and
   15:10 local time. Run the automation once to check the sensor.
4. Use the [snapshot automation](eink-snapshot.yaml) with the updated firmware.
   Run its actions once and check the MQTT publish action in its trace. Keep
   only one publisher on `eink/home/v1/snapshot`.

### What to check

The service returns multiple years. The sensor keeps the next 28 days,
including today, to fit within HA's state length limit. The template includes
collection IDs 5276 (recycling) and 5273 (garbage), accepts changed pickups,
ignores cancellations (`is_none`), and drops duplicates, holiday notices and
electronics drop-offs. To verify these IDs, replace `/zone/schedules?` with
`/zone/collections?` in the URL and append `&lang_cd=en_US`. Recycle Coach's
web app endpoints can change.

Each snapshot covers today and the next six dates in the HA time zone.
The boxes always run Sunday through Saturday. For example, on Saturday
the leftmost box shows tomorrow. Tuesday trash gets an icon like any
other pickup. A missing schedule leaves all seven initials visible.

Pickup information appears only in the weekday boxes. The main dashboard
uses the available space for the badges. For other messages, set `footer`
in the snapshot automation. A fresh message appears below the badges.
The firmware ignores the old `pickup` text in retained snapshots.

## MQTT fields

The [publisher](eink-snapshot.yaml) assigns the following optional fields
within the existing 1024-byte v1 payload. For example, `"..T.R.."` with
`weekday` set to `4` marks trash on Tuesday and recycling today, Thursday.

| Field | Meaning |
| --- | --- |
| `week` | Seven printable ASCII characters, Sunday first. `.` shows the initial, `T` a white can on black, `R` a white bin on blue, and `B` both icons in a split box. |
| `weekday` | Integer from 0 (Sunday) through 6 (Saturday). Send together with `week`. |
| `short_date` | Local month and day for the Date tile, such as `Dec 18`, up to eight printable ASCII characters. |
| `footer` | Optional message, up to 47 printable ASCII characters. Missing, empty or null leaves the footer hidden. |

The full `date` remains available for older firmware.
The panel uses it when the publisher omits the week. Additional event
codes fall back to the weekday initial until the firmware knows their
icons. No address or zone ID goes to the panel.

Run `python tests/test_pickups.py` with Jinja2, PyYAML and time zone data
available to check the feed parser and the publisher together.
