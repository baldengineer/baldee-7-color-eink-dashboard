# Queue a FeatherS3 Neo update

The [Home Assistant package](neo-ota.yaml) manages one display. The Neo reads the
request during a normal MQTT check-in. The [shared snapshot](eink-snapshot.yaml)
and other boards need no changes.

## Install once

1. Upload the OTA-enabled [Neo firmware](../firmware/FeatherS3Neo/README.md) by
   USB. Find its MQTT identifier in the discovery topic
   `homeassistant/device/eink-<12 lowercase hex digits>/config`. Use the station
   MAC, including leading zeroes. The Home Assistant device UUID will not work.
2. Use authenticated MQTT over TLS with persistent retained messages. Under
   `eink/home/v1/<id>/ota/`, allow HA to read and publish `request` and read
   `status`. Allow the Neo to read only its own request and publish only its
   own status. Allow the Neo to publish discovery to
   `homeassistant/sensor/<id>/ota_running/config` and
   `homeassistant/sensor/<id>/ota_stage/config`. Keep the existing snapshot,
   discovery and diagnostic permissions.
   Use one queue publisher per device.
3. Replace **every** `eink-000000000000` in a copy of the package with the Neo ID.
   Install it as `neo_ota.yaml` in your [HA packages directory](https://www.home-assistant.io/docs/configuration/packages/)
   when using `!include_dir_named`. For a named include, use
   `neo_ota: !include neo_ota.yaml` under `homeassistant.packages` with the file
   beside the main configuration. Check the configuration and restart HA.
4. Verify that `sensor.neo_ota_report` has the installed build at the next check-in
   and `sensor.neo_ota_queue` is idle. The raw request sensor can be unknown when
   the broker has no retained request. Keep the package's entity IDs unchanged.

## Update

Stage the signed, higher-numbered build on the private HTTPS host configured in
the firmware. In **Tools → Actions**, run **Queue Neo update** with that build.

```yaml
action: script.queue_neo_update
data:
  build: 22
```

Follow `sensor.neo_ota_queue` and its job, build, expiry (UTC Unix seconds) and
reason attributes. The Neo can defer for power or panel rest. The battery
minimum defaults to 3.60 V. Over USB serial, send `ota min` to read it,
`ota min 3.70` to change it or `ota min default` to restore the default.

Run **Cancel Neo update** (`script.cancel_neo_update`) to withdraw a waiting
request. Once the Neo has accepted it, cancellation cannot interrupt the
install. The last accepted device report can lag the hardware during this race.
The bottom line shows ` (3:07 PM): Update In Progress` with the current local
time before the download. The next permitted redraw restores the dashboard.

After completion, check `input_text.neo_ota_last_result` and the running build
on the Neo's MQTT device. A failed or rolled-back job requires a fresh request.
To retry after an interrupted HA connection, first let MQTT replay both topics
and check the queue. Keep the two text helpers managed by the package.

## Recovery and verification

The package uses [retained QoS 1 publications](https://www.home-assistant.io/actions/mqtt.publish/)
and checks the request echo. A single queued script handles changes. It records
the job ID before clearing a completed, canceled or expired request. HA
reconciles both retained topics on startup and checks expiry every minute.
The Neo also rejects requests older than the 24-hour deadline if HA was down.
An old helper alone never republishes a job.

If an echo is missing, check broker access in both directions before queuing
another release. If the request sensor reads `invalid`, inspect the retained
payload and the configured ID. Resolve the unexpected publisher before clearing
that exact request topic with an empty retained payload. Never publish secrets,
firmware or download URLs to MQTT.

Run `python tests/test_neo_ota_ha.py` with Jinja2 and PyYAML for offline checks.
For a bench test, power off the Neo, queue a build, restart HA and verify the
same ID and expiry return. Cancel it and verify a new MQTT subscription gets
no request. Power up the Neo and confirm the installed build stayed the same.
