# Chicago cart reminders

Home Assistant decides what to show. The dashboard reads one optional `pickup`
string from the existing retained MQTT snapshot. On the main screen a fresh
reminder fits under all six tiles. With a missing or null value the tiles use
their original spacing. Stale, waiting and climate views omit the reminder.

The [Chicago residential collection page](https://www.chicago.gov/city/en/sites/chicago-recycles/home/residential-recycling.html)
uses Recycle Coach. Get the exact address match once and keep only the service
zone in Home Assistant. The [zone lookup guide](https://github.com/mampfes/hacs_waste_collection_schedule/blob/master/doc/source/recyclecoach_com.md)
describes the combination of zone IDs. Chicago uses project `3003` and district
`CHICAGO`. Addresses on the same street can have different collection dates.

## Set up a new installation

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

## What to check

The service returns multiple years. The sensor keeps the next 28 days,
including today, to fit within HA's state length limit. The template includes
collection IDs 5276 (recycling) and 5273 (garbage), accepts changed pickups,
ignores cancellations (`is_none`), and drops duplicates, holiday notices and
electronics drop-offs. To verify these IDs, replace `/zone/schedules?` with
`/zone/collections?` in the URL and append `&lang_cd=en_US`. Recycle Coach's
web app endpoints can change.

Each snapshot checks today's and tomorrow's dates in the HA time zone.
Recycling always qualifies. Trash qualifies only when the **pickup date** is
not a Tuesday. For example, a Tuesday trash pickup stays hidden on Monday
and Tuesday. A Wednesday pickup reads **Trash tomorrow** on Tuesday and
**Trash today** on Wednesday. A missing schedule never generates a guessed
pickup. A feed can list one service further into the future than the other.

The wire format is printable ASCII, 1–47 characters, or JSON null. The
original v1 payload limit is 1024 bytes. No address, zone ID or schedule is
sent to the panel. Future date changes require no further firmware update.

Run `python tests/test_pickups.py` with Jinja2, PyYAML and time zone data
available to check the feed parser and the publisher together.
