# FeatherS3 Neo OTA implementation plan

Only the [FeatherS3 Neo](../firmware/FeatherS3Neo/README.md#over-the-air-updates) checks for firmware updates. The first OTA-capable sketch needs one USB upload. Use the [release tool](../tools/README.md) and [HA setup guide](neo-ota.md) to follow this plan.

## What the operator will see

1. Stage a private, signed Neo release. In Home Assistant, run **Queue Neo update** for the desired build. HA keeps the request available while the display sleeps. **Cancel Neo update** withdraws a waiting request.
2. The Neo checks for it during its ordinary MQTT session, every 60 seconds by default or 900 seconds in the deployment configuration. HA shows the running build, requested build, stage and any reason for waiting.
3. Once eligible, the board replaces the bottom status text for one frame. An update starting at 3:07 PM will show the following line.

   ```text
    (3:07 PM): Update In Progress
   ```

4. **Finish the display refresh before downloading or writing firmware.** The message stays visible through reboot. HA reports the result after the board checks in again. The next permitted automatic refresh restores the normal screen, even if the snapshot hasn't changed. The display can therefore still show the message for about three minutes after a quick update.

## Implementation order

Start with a USB build that reports its version and accepts a test request without writing firmware. Prove the queue, cancellation and display timing with that build. Then enable the installer on the bench, test rollback and finally qualify battery operation.

### 1. Prepare the Neo and the release

- Gate the feature on `ARDUINO_FEATHERS3NEO` and an explicit OTA build setting. Keep the other boards, [snapshot publisher](eink-snapshot.yaml), v1 JSON and ordinary check-in schedule unchanged.
- Pin the USB bootstrap and subsequent builds to Arduino-ESP32 3.3.11 and `esp32:esp32:um_feathers3neo:PartitionScheme=default_8MB`. The local Neo build's [partition table](https://github.com/espressif/arduino-esp32/blob/3.3.11/tools/partitions/default_8MB.csv) has `otadata` and two 3,342,336-byte app slots. Verify the actual board's layout, running slot and rollback behavior on USB before deployment. Keep a known-good USB recovery build.
- Add a release tool that embeds a strictly increasing build number at compile time, checks the application-only `FeatherS3Neo.ino.bin` size and produces a manifest containing format version, board, build, byte count and SHA-256. Sign the exact manifest bytes with ECDSA P-256/SHA-256. Embed only the verification key in firmware. Keep the signing key offline and outside the repository and synced folders.
- Serve the manifest, detached signature and image under an immutable build path on a private LAN HTTPS host. Use a fixed origin, validated server certificate and per-device read credentials. Reject redirects. The binary contains Wi-Fi and MQTT secrets. Keep it out of Git, public releases and [HA's unauthenticated `/local/` directory](https://www.home-assistant.io/integrations/http/#hosting-files).

### 2. Queue one job through Home Assistant

Use the existing [MAC-derived ID](../firmware/HAeInk/Diagnostics.h) in `eink/home/v1/<id>/ota/`. Use authenticated MQTT over TLS, QoS 1 and retained messages on both topics. Restrict writes to the indicated publisher.

| Suffix | Publisher | Payload |
| --- | --- | --- |
| `request` | HA | Schema version, unique job ID, device ID, board `um_feathers3neo`, numeric build and UTC expiry |
| `status` | Neo | Job ID, running and requested builds, stage, reason and UTC report time |

Add a single [queued script](https://www.home-assistant.io/docs/automation/modes/) for queue, cancel, expiry and completion. Use [`mqtt.publish`](https://www.home-assistant.io/actions/mqtt.publish/) and keep URLs, credentials and binaries out of MQTT.

- Allow one outstanding job. Store its ID, build and UTC expiry in a restorable text helper. Default to 24 hours. An automation routes terminal results and expiry through the same script, even if the Neo is offline. Reconcile retained request, status and expiry on HA restart.
- Check the current job ID inside the queued action before clearing a request with a [zero-byte retained publish](https://docs.oasis-open.org/mqtt/mqtt/v3.1.1/os/mqtt-v3.1.1-os.html). A delayed result must never clear a newer job. Once the device reports `starting`, cancellation can no longer interrupt the install.
- Use MQTT discovery for running build and OTA stage on the existing Neo device. Publish `idle` and the installed build on first check-in. Keep OTA status separate from the existing diagnostics buffers. Show `queued` from the active request and match `deferred`, `starting` and `installing` by ID. Keep the last result separately so an old message cannot revive a canceled job.

### 3. Decide at check-in

1. In [HAeInk.ino](../firmware/HAeInk/HAeInk.ino), subscribe to the device request before the shared snapshot. Dispatch by topic, consume every payload and stage only bounded input in the callback. Handle callbacks during subscribe and publish. An OTA message must never satisfy the snapshot receive flag.
2. Allow a short grace period for either arrival order within the existing [four-second receive budget](../firmware/HAeInk/PowerConfig.h). Measure the no-job cost. Never wait for a live HA reply. Discard unaccepted requests on disconnect, sleep or a live empty payload. Require a fresh delivery each session. Re-evaluate a deferred request on the normal check-in timer in always-awake mode too.
3. Require synchronized time. Reject malformed, expired, mistargeted, installed or older releases. Report permanent errors as `failed` if the job ID is valid. Replay a completed job's result without repeating the work. If power, panel health or the automatic refresh deadline blocks an update, report `deferred`, finish normal work and sleep. A deferred request alone triggers no refresh or extra wake.
4. Fetch only the small signed metadata over [verified HTTPS](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/protocols/esp_http_client.html#https-request). Verify its signature, target, build and size against the inactive slot. Poll MQTT for cancellation or replacement and recheck eligibility before accepting.
5. Save the job, previous view and phase in a separate, versioned NVS record. Publish `starting`, disconnect MQTT cleanly and shut down Wi-Fi for the panel cycle. Block deep sleep, unrelated redraws and normal reconnects until the attempt ends.

#### Power policy

Battery OTA starts at **3.6 V** by default, inclusive. Use the [serial controls](../firmware/FeatherS3Neo/README.md#battery-minimum-over-serial) to read or change it. Recheck the [unrounded voltage](../firmware/HAeInk/HuzzahBattery.h) before drawing and under Wi-Fi load before writing. Defer on an unstable or unknown reading without USB. Check `VBUS_SENSE` directly for USB power, including in always-awake builds. Respect the existing low-battery hold at 3.4 V and recovery at 3.5 V. Measure the worst voltage dip during panel refresh, flash writes and reboot on the bench.

### 4. Make the footer a prerequisite

- In [DashboardState.h](../firmware/HAeInk/DashboardState.h), add a distinct automatic update frame, eligible even with a duplicate snapshot. Enforce 180 seconds from the last panel hibernation using the existing boot recovery credit. A tap's 30-second exception cannot authorize it. Merge a due dashboard refresh into this frame.
- Just before drawing, read `currentTime()` once. Convert UTC using [DST-aware local time](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/system/system_time.html#timezones) matching HA, defaulting to Chicago. Use a 12-hour clock, no leading hour zero, two minute digits and uppercase AM/PM. Preserve the leading space, parentheses, colon and capitalization in ` (<current time>): Update In Progress`. The snapshot's `time` is the sampling time and may be old.
- In [Dashboard.h](../firmware/HAeInk/Dashboard.h), use a temporary main-view frame with a local footer override. Preserve the cached HA footer and requested view. For stale or waiting data keep the warning and draw the same bottom line explicitly. Entries normally uses the space for a graph. Never cover the low-battery icon. Freeze the string across all 28 pages.
- Make `servicePanel()` return a distinct success result for this frame. Require a verified `refreshHistory.startFrame()`, successful [showFrame()](../firmware/HAeInk/Panel.h) including BUSY checks, power-off and hibernation, then a valid saved sleep bound and successful `refreshHistory.complete()`. Update display diagnostics as usual. Any failure stops the install. Never flash percentages or force a second immediate redraw.

### 5. Install, verify and recover

1. After the successful frame, rejoin Wi-Fi immediately, recheck power and expiry, and report `installing`. Stream the application in bounded chunks to the inactive slot using [ESP-IDF's OTA APIs](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/system/ota.html). Bound connection, idle and overall time. Require a successful HTTP response, exact length, matching SHA-256 and successful `esp_ota_end()` before selecting the new boot slot. Leave the bootloader, partition table and previous app intact.
2. Record the expected build and slot before switching. Reboot. The installed Arduino core enables rollback but [normally confirms the app during startup](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-misc.c#L264-L328). Override `verifyRollbackLater()` for OTA-enabled Neo builds. On a pending first boot, inhibit sleep and run a bounded self-test of build identity, storage, scheduler and a successful authenticated MQTT check-in. Confirm via `esp_ota_mark_app_valid_cancel_rollback()` only on success. On failure or timeout roll back. An outage during this test can therefore revert a good build.
3. Reconcile the running build, slot and NVS phase on every boot. Report `confirmed` only from the validated new image, or `rolled_back` from the previous one. Preserve the result through lost acknowledgments and republish on reconnect. Keep this record independent of panel history and RTC sleep state. Write only on transitions.
4. Before switching slots, abort a failed transfer and keep the existing build. Retry transient metadata fetch errors on at most three scheduled check-ins before expiry. After `starting`, treat an interrupted or failed attempt as terminal and require a new job ID. Recover the saved view and queue a normal guarded redraw after the update frame, including on failure or rollback. Keep the battery hold and panel fault rules in force.

## Acceptance checks

| Stage | Evidence required before rollout |
| --- | --- |
| Host tests | Test both MQTT arrival orders, duplicates, missing or canceled jobs, expiry, delayed results, HA restart, wrong target, downgrade, bad signature, oversize image and invalid time. Exercise 60 s, 900 s and always-awake schedules. Check power boundaries and the 179/180 s guard with simultaneous taps. |
| Display | Test noon, midnight, DST transitions, a stale snapshot clock, Entries, waiting, duplicate samples and an existing HA footer. With FreeSansBold12pt7b the widest of 1,440 labels measures 367 pixels in the 570-pixel footer. All fit in rows 422–444. Confirm on the panel and verify no image request or app write precedes successful hibernation and history save. |
| Build and bench | Compile the Neo with OTA on and off, check flash, stack and TLS heap, and regression-build the other targets. Exercise two successive signed releases to swap slots both ways. Compare check-in and sleep behavior without a job. |
| Failure injection | Test blocked BUSY, history write failure, interrupted network, corrupt image, reset mid-write, reset before confirmation and a deliberately failing new app. Verify the old build boots, the same job never loops, HA receives the correct result and the original footer returns after the guard. Demonstrate USB recovery. |
