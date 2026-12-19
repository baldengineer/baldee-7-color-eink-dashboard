# Adaptive eInk dashboard plan

Keep the date, pickup strip, controller readings, Chicago weather and garage temperature in their familiar positions. Configure the six tiles and maintenance footer in Home Assistant. Changes travel through the retained MQTT snapshot. No web server, credentials or rules editor on the frame.

## Delivery plan

1. **Baseline and recovery.** Identify the Neo by USB identity, HA diagnostics and its last verified build. Preserve that build, private headers, publisher definition and dashboard configuration. Keep the existing eInk views, including their device diagnostics.
2. **Develop in parallel against the contract below.** Extend the shared decoder, display and RTC storage. Build the settings helpers, preview and controls using native Home Assistant cards. Build a single replacement for the existing snapshot publisher and test its rule decisions with simulated readings. Do not run competing retained publishers.
3. **Integrate.** Exercise the publisher and decoder together, including missing readings, worst-case payload, delayed messages, both temperature units, force expiry, presence changes and a simultaneous snow, dishwasher, garage and low battery case. Compile an OTA-capable Neo image in private storage. Check rendered tiles at the physical resolution.
4. **Stage Home Assistant.** Add helpers, initialize new ones only, and add settings alongside the existing views. Verify template outputs and compare live definitions against the baseline before switching the publisher. Keep the previous automation ID. Ensure the existing frame can consume both payloads.
5. **Commission.** Install the next numbered build over verified USB, retaining settings, OTA support and refresh history. Observe a broker check-in, accepted snapshot, render, hibernation and healthy HA diagnostics. Exercise a temporary tile override and verify return to normal. Do not skip panel rest, stale-data, away, low-battery or update protections.
6. **Handoff.** Document controls, fallbacks, actual checks and recovery. Commit only related source, tests and documentation locally. Never include credentials or binaries. Restore the saved publisher first if a deployment fails. Reflash the saved image if firmware recovery is needed.

## Decisions

- Read defaults left to right, middle row then bottom row. Start with Date, Sun, Garage, Kitchen, Plants and Lab. Each position has its own default and dynamic switch. Overrides follow the chosen content, even if it moves to another position. Avoid rotating messages.
- Forecast becomes tomorrow after sunset. Snow or rain in the selected window can replace the next sun event. Cold garage history replaces garage humidity, with separate enter and exit thresholds. Kitchen yields to a running dishwasher and a recent confirmed finish. Accumulate time above the plant lux threshold from local midnight. Show the lowest qualifying selected battery and count additional warnings in the footer. Unknown readings must never fabricate a zero or an appliance event.
- Publish every 15 minutes by default and pause while away. Allow shorter or longer cadence within the existing 35-minute freshness limit. Preserve wake, rest and warning behavior. Lab yields to the connected 3D printer unless Printer has its own slot. Publish on printer transitions and the first finish estimate, then every five minutes while printing.
- Show the six decisions and their reasons from the most recent publication separately from the physical frame's last refresh. A temporary override can test any slot. Expire it automatically and visibly identify simulated values.

## Optional v1 wire extension

Keep the original fields and 1,024-byte limit. The three-field pause command is unchanged. A missing `ui` means legacy rendering. Temperatures in existing fields remain Fahrenheit on the wire. HA publishes an optional object with these keys.

| Key | Type and meaning |
| --- | --- |
| t | Six strings. Allowed codes are date, today, tomorrow, sun, precip, garage, trend, kitchen, lab, plants, wash, printer, blank |
| printer | Required for a printer tile. A positive integer from 1 to 65535 gives minutes remaining. Otherwise the value is idle, printing, paused or error. Omitted when the tile is absent. |
| sun, p, w | Local sun time, precipitation window, dishwasher time. Printable ASCII, at most 12 bytes each, null if unknown |
| rise, snow, done | Booleans for sunrise, snow and completed wash |
| m, g | Minutes of bright light today (0–1500 or null), goal in minutes (0–1440) |
| hours | Integer hours of garage history, 1–6. The controller retains 15-minute buckets with gaps across sleep |
| f, step | Fahrenheit flag and rounding increment in quarters of the chosen degree (1, 2 or 4) |
| alt | Kept as `forecast` for older firmware. The current decoder accepts `forecast` or `climate` and always uses the six tiles in `t`. |

Use the existing 47-byte ASCII footer. Keep update progress and fault screens higher priority. Settings start at 40% precipitation over six hours, 2 °C garage entry and 4 °C exit, one hour of dishwasher completion, 3,000 lx and eight hours of plant light, 20% low and 10% critical battery, Celsius and quarter degrees.
