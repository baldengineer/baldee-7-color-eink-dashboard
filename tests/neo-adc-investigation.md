# FeatherS3 Neo battery investigation

Offline review of the December 18, 2026 run · [investigation brief](neo-adc-investigation-prompt.md)

**Test the ESP32-S3 oneshot channel-release fix first.** The installed driver
leaves the ADC pad selected after conversion. Espressif has fixed sustained
GPIO loading in this path. The Neo's high-resistance divider makes even a
few microamps significant. I verified the missing release in the baseline
binary and reproduced the application's acceptance of a low burst. We still
need to see whether GPIO2 actually drops on this board and why only some
bursts are affected.

Keep the current attenuation and protection policy. In a private comparison
build, change only the HAL cleanup per [Espressif's 5.5 backport
`01c218f`](https://github.com/espressif/esp-idf/commit/01c218f235e97928c71902d8ad1583afe7f7677f).
Do not deploy a correction based on the reported voltage alone.

## What the records establish

I rechecked the local `docs/measurements/2026-12-18-neo-battery-` files
(`validation.md`, `validation.csv`, `mqtt.csv`, outside Git). All times
below are Central. Of 130 validation rows, 116 were valid BAT pairs
(59 on build 15, 57 on 16). Joining the 96 MQTT rows on equal uptime
and receipt within 10 s gave 78 overlaps. All agreed numerically or were
both empty, including 72 valid pairs and two confirmed nulls.
`battery_present` means a numeric field. No independent panel readings
were logged during the sweep.

| Build and time | Evidence | Interpretation |
| --- | --- | --- |
| 15, 21:02:11 and 21:47:11 | 2.91 and 2.92 V at a 4.20 V setting, about 7 and 47 s after the reported refresh | No matching loaded window. Keep separate from pairs. |
| 15, 21:48:10 | 2.92 V at uptime 3060 s. 50 loaded readings averaged 4.200040 V, range 4.199579–4.200578 V | About 107 s after the 21:46:24 refresh. No direct MQTT capture yet. |
| 15, 21:49:10 and 21:50:09 | Unknown at 3120 s, then 2.93 V at 3180 s. MQTT at 21:50:11 agrees. 171 readings averaged 4.200055 V, range 4.199747–4.200490 V | The low was in the payload about 226 s after the same refresh. Seven subsequent 4.06 V reports at unchanged setting. |
| 15, five fresh uptimes | HA unknown at 21:35, 21:42, 21:44, 21:45 and 21:49 | All more than 120 s after refresh. No matching raw MQTT evidence to classify these as ADC rejections. |
| 16, 22:16:11 and 23:01:10 | MQTT nulls about 4 and 9 s after refresh by HA time. First window averaged 4.19003 V, second pairing ambiguous | A null and a numeric low take different paths. Timing warrants a comparison. Another report 14 s after refresh was normal. |
| 17, 23:32–23:36, from the brief | Refresh 23:32:04, 2.92 V six seconds later, 4.06 V at 23:33:11 with continuous uptime. Telemetry expired 23:36:11 | No paired measurement. Three minutes is the configured expiry. The ground clip was later found disconnected. Its failure time is unknown. |

The four-wire source readbacks above 35 mA at 1 NPLC are **load-window
proxies**. They weigh against a sustained BAT collapse during those windows.
They cannot resolve the exact ADC interval, a brief dip or a moving ground.
The 21:50 window can include the *next* frame. A refresh timestamp gives
neither the actual wake count nor the kind of frame.

For each build I averaged `1000 × (reported_v − bat_readback_v)` over
`valid=1, direction=down` (11 plateaus × 3). The bias was −132.7 mV on
15 and −108.5 mV on 16. At 4.19 V it was −133.4 versus −116.7 mV.
At 4.20 V the usual values were 4.06 and 4.08 V. None of the 66 pairs
met ±50 mV. This sequential, single-board comparison supports a small
bias improvement at 6 dB. It cannot establish a cure for the −1.28 V
excursion. Build 16 still produced nulls.

## Why the filter accepts 2.92 V

[HuzzahBattery.h](../firmware/HAeInk/HuzzahBattery.h#L8-L38) uses
`Vbat = sum(mV) × 0.0037625 / 16` on the Neo. The inputs are calibrated
integer millivolts. Each sample must represent 2.50–4.50 V
inclusive (665–1196 mV). A failure returns NaN immediately. After all
16, the maximum allowed span is 0.300 V **at BAT**. Hence 79 mV at GPIO2
passes (297.24 mV at BAT) and 80 fails (301 mV). The sum fits in 32 bits.

| Synthetic Neo input (mV) | Actual host result |
| --- | --- |
| 16 × 1116 | 4.19895 V, reports 4.20 |
| 15 × 1116 and one 776, any position | 1.27925 V span, NaN after 16 calls. The inverse step with only the first sample normal also fails. |
| 16 × 776 or 16 × 779 | 2.91970 or 2.93099 V, accepted, low latch set |
| 761, 763, …, 791 | Mean 776, accepted. The burst need not be flat. |
| Zero in position k, or an implausible value | NaN on call k, only k−1 delay requests. Invalid input preserves either latch state. |
| Sustained 903, then 930, then 931 | Hold, remain held, recover. 904 by itself does not trip. |

There is a stronger constraint than the mean. Rounding to 2.92 requires
an integer sum S of 12,397–12,438 mV. For any contributing sample x,
`|16x − S| ≤ 15 × 79`, so **every sample must be 701–851 mV**.
For 2.93 the sum is 12,439–12,481 and every sample is 704–854 mV.
Even one normal sample near 1079 mV (the usual 4.06 V) rules out either
result. This assumes the firmware ran as written and the message belongs
to that burst. The reports alone cannot distinguish a truly low cell
from a coherent measurement error.

There is no initial discard. The host test verifies one `delay(1)` before
each call after the first. [Arduino delay](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-misc.c#L212-L214)
requests one RTOS tick with the installed 1 kHz configuration. Fifteen
requests do not guarantee 15.000 ms or exact sampling phase.

## Which reading owns each decision

The archived builds 15 and 17 matched **43/43** tracked `.h` and `.ino`
files at `274d58f` under `firmware/{HAeInk,FeatherS3Neo}` with line endings
normalized. Build 16 matched 42/43. Removing its single global
`analogSetAttenuation(ADC_6db)` in `FeatherS3Neo.ino::configureBoard()`
matched the last file. The pre-investigation HEAD `6e3eb9c` removes the
alternate view and double tap, changes climate and scheduling state and
bumps the RTC checkpoint from v14 to v15. Timing can differ. The divider,
acceptance, battery call sites, latch, serialization and OTA voltage tests
are unchanged. Line numbers below refer to **274d58f**, obtainable with
`git show 274d58f:firmware/HAeInk/<file>`.

Every completed call site feeds `DashboardState.h:54–65`. It stores the
new value **even on NaN**. A valid unrounded value ≤3.40 V sets low,
≥3.50 V clears it. Anything between or invalid preserves the latch.
`batteryShown` records the last completed frame separately.

[HAeInk.ino](../firmware/HAeInk/HAeInk.ino) lines 722–750 give the loop
order. Each stage can skip work and the network spans multiple iterations.

1. **Periodic** (425–446, 743). Outside a gesture hold, sample when
   unsampled or at least 60 s since the last Thermo service, including
   while low and offline. This can precede radio startup or run during
   another network phase. The timer is shared with pre-draw service.
2. **MQTT** (336, 547–573, 685–705). A connection sets diagnostics
   pending. When due after the snapshot/inbox waits, take a fresh burst
   with Wi-Fi active. Observe it, serialize it immediately and publish
   non-retained QoS 1. [Diagnostics.h](../firmware/HAeInk/Diagnostics.h#L121-L181)
   rounds plausible values to cents, otherwise sends JSON null. Uptime
   spans sleeps. `last_refresh` is the last successful completion.
   Neither a restored voltage nor the panel digits supply this field.
3. **OTA if requested** ([NeoOta.h](../firmware/HAeInk/NeoOta.h#L111-L116)
   111–116, 206–247, 257–308). Each reached `powerOk()` observes **another**
   burst. After clock, fault, pause and rest checks, test before and after
   manifest preflight, again with radio off before the footer draw, then
   after reconnect, after opening HTTPS immediately before flash begin
   (`NeoOtaTransfer.h:220–232`), and after download before changing the boot
   slot. No check per chunk. Failure before starting defers, later failure
   stops installation. The footer uses the radio-off check. It bypasses
   ordinary sensor service. A normal check-in with no job skips these reads.
4. **Ordinary draw** (467–495, 498–537, 745–750). Normally wait until
   offline. A due draw calls `serviceSensors(true)`. Skip if sampled <1 s
   ago. Also skip the ADC if already latched low. Otherwise sample again,
   then recheck whether a frame is due. `DashboardState.h:137–210` applies
   the panel guards (180 s automatic, 30 s manual). Low queues the empty
   icon once and suppresses normal frames. A later valid recovery can
   cancel it before it draws. `Dashboard.h:460–467` prioritizes that icon,
   then outage, then the dashboard using the latest stored value.
   `HeaderValues.h:47–52` formats cents or hides NaN. A normal-looking
   retained frame does not contradict an intervening low MQTT result.

**Sleep** (`HAeInk.ino:347–404,767–786`, `DashboardSession.h:9–18`,
[HuzzahSleep.h](../firmware/HAeInk/HuzzahSleep.h#L13-L67)). A valid
timer/EXT0 resume restores a checked session image including voltage,
low/shown flags, sensor age, diagnostics and logical time. Driver handles
are outside it. A cold or failed restore can recover a completed battery
frame from NVS (`HuzzahHistory.h:16–46`), setting both flags. It cannot
supply a fresh voltage. Ordinary uptime and reset reason can therefore
span many deep wakes. An invalid deep checkpoint disables further deep
sleep for that boot.

## Installed acquisition path

Local Arduino package paths are relative to
`%LOCALAPPDATA%/Arduino15/packages/esp32`. `tools/esp32s3-libs/3.3.11/versions.txt:2`
identifies **ESP-IDF v5.5.5, b774170ff46**. The following links use that
release or Arduino-ESP32 3.3.11.

- The [Neo variant](https://github.com/espressif/arduino-esp32/blob/3.3.11/variants/um_feathers3neo/pins_arduino.h#L13-L68)
  sets `VBAT_SENSE=2`. [S3 mapping](https://github.com/espressif/esp-idf/blob/v5.5.5/components/soc/esp32s3/include/soc/adc_channel.h#L12-L13)
  gives ADC1 channel 1. A2 is GPIO14. The sketch uses 5/6/12/14 for the
  panel, SPI 35/36/37, I²C 8/9, INT1 18, VBUS 15, LED 13 and RGB power
  39. Only CS and reset are held. No other application owner or second
  ADC channel was found (`FeatherS3Neo.ino:7–24`, `Esp32Board.h:59–87`,
  `HuzzahPower.h:31–65`). The [Wi-Fi sharing restriction](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/peripherals/adc_oneshot.html#hardware-limitations)
  concerns ADC2. RF and power coupling remain possible on ADC1.
- [Arduino HAL](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-adc.c#L62-L120)
  defaults to 12 bits and `ADC_11db` (enum 3,
  [IDF 12 dB](https://github.com/espressif/esp-idf/blob/v5.5.5/components/hal/include/hal/adc_types.h#L48-L52)).
  [Initialization](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-adc.c#L244-L276)
  lazily allocates a unit, claims the pin via PeriMan and configures the
  channel. [Calibrated reads](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-adc.c#L320-L372)
  lazily create one curve handle per unit. Normal RAM handles survive
  light sleep, are rebuilt after deep wake, and can be deleted on last
  detach. [Sleep modes](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/system/sleep_modes.html#external-wakeup-ext0)
  explain why arming EXT0 can keep RTC peripherals powered. Measure pad
  state across sleep independently of software initialization.
- [Global vs pin settings](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-adc.c#L123-L229).
  The global call sets future defaults and reconfigures active channels
  and calibration. Build 16 used it before the first conversion on every
  boot. The per-pin call before ownership logs and does nothing. After
  ownership it changes channel attenuation without rebuilding calibration.
  [Resolution mapping](https://github.com/espressif/arduino-esp32/blob/3.3.11/cores/esp32/esp32-hal-adc.c#L284-L318)
  scales raw `analogRead` on S3, leaving this mV path alone.
- [IDF oneshot](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_adc/adc_oneshot.c#L189-L244)
  sets up the [floating analog GPIO](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_driver_gpio/src/gpio.c#L445-L460),
  locks the unit, applies channel settings and hardware calibration,
  converts and unlocks. [Startup](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_adc/adc_common.c#L59-L81)
  caches [initial codes](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_hw_support/adc_share_hw_ctrl.c#L61-L102)
  from eFuse or hardware self-calibration. Separately, the
  [calibrated helper](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_adc/adc_oneshot.c#L327-L342)
  passes that single raw result to the [eFuse-derived curve](https://github.com/espressif/esp-idf/blob/v5.5.5/components/esp_adc/adc_cali_curve_fitting.c#L127-L178).
  On S3 the [calibration scheme](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/peripherals/adc_calibration.html)
  varies with attenuation, without channel compensation.
- A busy unit at creation can return `ESP_ERR_NOT_FOUND`, and a refused
  read lock returns `ESP_ERR_TIMEOUT`. Recognized initialization, calibration
  creation or calibrated-read failures surface as **zero** and abort the
  application burst. The Arduino mV path drops the mapping status at line
  326 and can return the previous success code on failed pin claim at
  260–262. IDF line 196 ignores the nested GPIO setup result. Check these
  explicitly in the trace. The mapping here is valid. S3 HAL's raw validity
  test is specific to ADC2. ADC1 success does not certify analog accuracy.

## Ranked causes and the smallest candidate fix

1. **ADC loading of the divider, especially between conversions.**
   [Espressif issue #19442](https://github.com/espressif/esp-idf/issues/19442)
   describes a sustained drop on another S3 with a different divider,
   channel, capacitor and sampling period. In [v5.5.5](https://github.com/espressif/esp-idf/blob/v5.5.5/components/hal/adc_oneshot_hal.c#L84-L88)
   setup selects the pad. [Conversion cleanup](https://github.com/espressif/esp-idf/blob/v5.5.5/components/hal/adc_oneshot_hal.c#L136-L168)
   calls only [an empty S3 helper](https://github.com/espressif/esp-idf/blob/v5.5.5/components/hal/esp32s3/include/hal/adc_ll.h#L1211-L1214).
   The [actual clear](https://github.com/espressif/esp-idf/blob/v5.5.5/components/hal/esp32s3/include/hal/adc_ll.h#L940-L964)
   is separate. This is a concrete exposure. The same code also runs on
   normal wakes. Selection alone cannot explain when or how much current
   flows. A normal-to-low step inside one burst predicts rejection.
   An already loaded node, a previous burst this wake, or repeatable
   within-aperture loading could instead yield 16 low samples.
2. **BAT, ground or sense intermittency under load.** The loose clip
   makes this especially important on build 17. Verify connections first.
   Stable loaded windows, no reported manipulation at 21:48/50 and
   continuing uptime weaken a prolonged collapse. There is no simultaneous
   local waveform and no evidence dating the clip fault to build 15.
3. **Other ADC acquisition or reference shift.** Supply/RF coupling,
   high source impedance during sampling or wake-dependent analog state
   could shift the whole burst. Near-refresh events make timing worth
   testing. Elsewhere there are ordinary post-refresh results, and multiple
   low reports minutes apart. There are no raw counts to distinguish these
   effects. Ordinary independent noise is a poor fit to the span bound.
4. **Calibration, configuration or driver failure.** A wrong attenuation
   or curve could give consistent wrong mV. No competing setter was found,
   a fixed curve is deterministic, and recognized errors explain nulls
   much better than a narrow numeric low. A static divider or gain error
   could contribute to the normal bias.
5. **Stale state, wrong burst or reporting error.** Possible for an
   individual unpaired observation or a panel comparison. Fresh MQTT reads,
   advancing uptime, the direct 21:50 payload and agreement in all 78
   overlaps weigh against an HA-only explanation.

### Magnitude and settling

The [Neo P1 schematic, sheet 1, SENSE PINS](https://github.com/UnexpectedMaker/esp32s3/blob/aa22c4a3a56539befe914a3b05787dc608d17b3a/schematics/schematic-feathers3-neo.pdf)
shows continuous VBAT → R2 442 kΩ → IO2 → R5 160 kΩ → GND. C3 is on VBAT.
There is no shunt capacitor drawn at IO2. Confirm the actual board revision.

- At 4.20 V the ideal node is 1.11628 V and divider current is 6.98 µA.
  With Rth = 117.48 kΩ, a drop to 0.776 V would require about 2.90 µA
  extra sink, equivalent to a 268 kΩ shunt **if entirely electrical**.
  Only an independent probe can establish that voltage drop here.
- A freely recovering node has τ = Rth × C. Illustrative 10 and 100 pF
  totals give 1.17 and 11.75 µs. A full 1 ms gap would easily recharge
  these. A persistent load or charge drawn in each sampling aperture is
  different. The [100 nF noise example](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/peripherals/adc_calibration.html#minimize-noise)
  would give τ ≈ 11.75 ms and roughly 54 ms to settle within 1%. It can
  obscure genuine dips. Avoid changing capacitance or spacing in the first comparison.
- A probe to ground scales ideal voltage by `Rp / (Rp + Rth)`.
  At 4.20 V a 1, 10 or 100 MΩ probe alone adds roughly 442, 49 or 5 mV
  of BAT-equivalent error. Prefer ≥100 MΩ, low capacitance and low input
  bias. Record actual R and C and repeat without the probe. Probe capacitance
  can hide a sampling transient even when DC loading is small.

### Binary verification

The archived 15 and 17 ELFs have byte-identical setup, read and conversion
functions. In both, `adc_oneshot_hal_setup` writes the channel mask to
SENS+0x0c at 0x42060834 (field bits 30:19, channel 1 mask 0x002).
`adc_oneshot_read` calls convert at 0x4205a3e6 before releasing the lock.
In `adc_oneshot_hal_convert` (0x42060868, 206 bytes), ADC1 writes at
0x42060904 and 0x42060914 toggle START, bit 17. The raw result path at
0x420608b8 returns via 0x420608dc without clearing the pad. Build 16 also
links a 206-byte converter, at 0x42060930.

I cross-compiled the tagged HAL files against the installed S3 headers.
The v5.5.5 conversion text matched the installed `libhal.a` section byte
for byte. [v5.5.7 lines 166–168](https://github.com/espressif/esp-idf/blob/v5.5.7/components/hal/adc_oneshot_hal.c#L166-L168)
add just `adc_oneshot_ll_disable_channel(hal->unit);` to this file,
after the final disable-all call, still inside the driver's critical
section. The new 244-byte routine masks with 0x8007ffff and stores at
offset +0x89 before returning. This verifies code generation only.

For the Neo-only A/B test, rebuild the matching private HAL with this
single change, or use a compatible core verified to contain it. Check the
final map and disassembly. Changing just a sketch header does not rebuild
precompiled IDF. Avoid an unlocked register write after the public read
returns. Leave the original HUZZAH32 package untouched.

## Decisive experiment, pending explicit approval

No hardware access, HA or OTA operations, flashing or production changes
were performed. Use a private build based on the tested revision. Keep the
OTA queue idle. The following describes a proposed trace, disabled by default.

### One conversion per sample

Gate with `#if defined(ARDUINO_FEATHERS3NEO) && HA_EINK_ADC_TRACE`.
In a private copy of
the Arduino mV path, instrument lookup, pin claim, unit/channel setup and
curve creation. Replace just the calibrated helper call with its two IDF
steps using **the same handles**. The following is pseudocode.

```c
slot->read_status = adc_oneshot_read(unit, channel, &slot->raw);
if (slot->read_status == ESP_OK) {
    slot->cal_status = adc_cali_raw_to_voltage(curve, slot->raw, &slot->mv);
}
```

Initialize skipped stages as unattempted. Preserve the original zero/error
mapping, early exits, delays and comparison order. Never pair separate
`analogRead()` and `analogReadMilliVolts()` calls. Do not create a second
ADC1 owner.

- Allocate a bounded record before the burst. Tag build, boot/wake/burst
  sequence, periodic/draw/MQTT/specific OTA gate, reset and wake causes,
  deep restore result, EXT0 armed, time from boot and last light wake,
  session uptime, time since successful refresh (or unknown), radio mode,
  association/network phase, VBUS, channel, width, attenuation, handle
  generation and whether this is the first use this wake.
- Mark each actual conversion with a spare, verified GPIO pulse and timestamp
  start/end in µs. Record attempt index, all applicable statuses, raw and mV
  with validity flags. Read the S3 `SENS_SAR1_EN_PAD` field before first
  setup, before/after conversions while accessible and before sleep. Record
  the burst count, sum/min/max, rejection reason and failing index
  (init/read/calibration, implausible, span, accepted), unrounded result,
  low before/after and frame outcome. Associate the exact MQTT field,
  uptime and publish result with its burst ID.
- Buffer in RAM. No per-sample serial, MQTT, dynamic allocation or flash
  writes. Drain after the observation interval to an isolated, receive-only
  UART logger with no VBUS or backfeed. If deferring across deep sleep, use
  a separate bounded RTC record with version, checksum, sequence and drop
  count. Check RTC headroom. Never retain handles. USB on GPIO15 disables
  both sleep paths ([HuzzahPower.h](../firmware/HAeInk/HuzzahPower.h#L52-L94))
  and changes the experiment.

### Synchronized capture and decision

With power off, verify and secure force HI/LO and both Kelvin sense leads
at the board, continuity, polarity and probe returns. Keep battery and USB
disconnected for a sole-source run. Ensure no scope or logger ground
bypasses LO. Verify remote sense, compliance and local BAT before testing.
Use simultaneous differential measurements of BAT and the R2/R5 junction
relative to the same local GND. If available also record board GND versus
source LO and local 3V3. Use the marker for segmented acquisition with
pretrigger, enough bandwidth to resolve sampling transients and a longer
record spanning adjacent bursts and sleep. Check for probe-induced changes.

At fixed 4.20 V compare radio-off periodic wakes, associated MQTT windows,
the first two actual wakes after a refresh and later wakes out past four
minutes. Include same-wake bursts after a draw and true deep boots. Match
cadence, firmware, wiring and attenuation. Count bursts and failures by
caller, prior conversion and wake class. Start with baseline A, then B
with channel release, then revert to A. A clean short B run without a
reproduced A failure is inconclusive.

| Aligned observation | Decision |
| --- | --- |
| Local BAT falls with GPIO2 tracking the divider ratio, or return shifts | Investigate supply, leads and ground. Preserve real low protection. |
| BAT steady, GPIO2 falls after a conversion, stays depressed while selected, recovers on release in B and repeats in A | Strong evidence for the HAL fix. Verify the physical recovery and raw counts together. |
| GPIO2 recovers between samples or ramps during the burst | Compare spacing and first versus later samples separately. Validate transient response before choosing settling time or buffering. |
| BAT and GPIO2 stable at sufficient bandwidth, raw falls | Check local 3V3, pin mux, attenuation registers, reference, wake and RF timing. A slow probe cannot exclude aperture loading. |
| Same raw, different calibrated mV for the same settings | Inspect curve creation, handle lifetime and calibration state. Non-OK status should instead lead to an invalid burst. |
| Trace result disagrees with serialized value or subscriber | Follow sequence, caller, uptime, publish and reception. Separate retries, expiry and panel persistence. |

Adopt the release fix for this symptom only if the pad trace, node and
raw counts support loading and the fault follows the A/B change.
Before accepting B, repeat the loaded voltage sweep through real hold and
recovery, verify unrounded decisions against BAT, and compare bias, nulls,
coherent lows and sleep current. On build 15, 3.50 V physically read 3.38
and 3.60 read 3.47, so correcting loading could shift real trip points.
Test sustained low and rapid drops. Do not filter a particular result,
discard a first low or reuse a previous high. Values below the existing
2.50 V plausibility floor are invalid and cannot newly assert the latch.

[NeoOtaPolicy.h:10–15](../firmware/HAeInk/NeoOtaPolicy.h#L10-L15) requires
healthy storage at the caller and a clear low latch. On battery each fresh
reading must also be valid and ≥ the stored minimum (3.600 V during this
run, configurable 3.500–4.200 V). USB bypasses the voltage minimum and
validity check only if the latch is clear. Rounded 3.40, 3.50 and 3.60
cannot resolve these boundaries. Test update decisions with mocks, without
attempting a low-voltage flash. Keep the HUZZAH32 GPIO35 ×2 path unchanged.

## Reproduction

From the repository root in PowerShell with MSYS2 UCRT GCC 14.1,
ArduinoJson 7.3.2 and assertions enabled, **13/13 host runs passed**.
Adjust the compiler and library paths to the local installation.
The expanded [burst test](huzzah-battery.cpp) also passed for both boards
against the `274d58f` headers. The [installer test](neo-ota-lifecycle.cpp)
simulates a prior 4.06 V report followed by 2.9197 V, NaN or 3.599 V.
Each fresh check blocked preflight. Only the first set low. The mocks
exercise decisions and delay requests. Physical timing and voltage require
bench validation.

```powershell
$env:Path = "C:\msys64\ucrt64\bin;" + $env:Path
$json = "$env:LOCALAPPDATA/HA-eInk/sketchbook/libraries/ArduinoJson-7.3.2/src"
$out = "build/neo-adc-investigation"
New-Item -ItemType Directory -Force -Path $out | Out-Null
function Invoke-AdcCheck($name, $board, $period = 60, $mode = "") {
  $flags = @("-DARDUINO_$board", "-DHA_EINK_UPDATE_SECONDS=$period")
  if ($mode) { $flags += "-DHA_EINK_$mode=1" }
  g++.exe -std=c++17 "-I$json" @flags "tests/$name.cpp" -o "$out/check.exe"
  if ($LASTEXITCODE) { throw "compile $name" }
  & "$out/check.exe"
  if ($LASTEXITCODE) { throw "run $name" }
}
foreach ($board in "FEATHERS3NEO","FEATHER_ESP32") {
  foreach ($name in "huzzah-battery","huzzah-board","huzzah-sleep","diagnostics") {
    Invoke-AdcCheck $name $board
  }
}
foreach ($name in "neo-ota-policy","neo-ota-lifecycle","neo-ota-transfer") {
  Invoke-AdcCheck $name FEATHERS3NEO
}
Invoke-AdcCheck neo-ota-lifecycle FEATHERS3NEO 900 OTA_DRY_RUN
Invoke-AdcCheck neo-ota-lifecycle FEATHERS3NEO 900 ALWAYS_AWAKE
```

For the isolated object comparison, save Espressif's
[v5.5.5](https://raw.githubusercontent.com/espressif/esp-idf/v5.5.5/components/hal/adc_oneshot_hal.c)
and [v5.5.7](https://raw.githubusercontent.com/espressif/esp-idf/v5.5.7/components/hal/adc_oneshot_hal.c)
`adc_oneshot_hal.c` files as `v5.5.5.c` and `v5.5.7.c` in the output
directory. These commands compile individual objects only.

```powershell
$base="$env:LOCALAPPDATA/Arduino15/packages/esp32/tools"
$sdk="$base/esp32s3-libs/3.3.11"
$tool="$base/esp-x32/2601/bin/xtensa-esp32s3-elf"
$out="build/neo-adc-investigation"
foreach ($v in "v5.5.5","v5.5.7") {
  & "$tool-gcc.exe" -c "@$sdk/flags/c_flags" -Os "@$sdk/flags/defines" -iprefix "$sdk/include/" "@$sdk/flags/includes" "-I$sdk/qio_qspi/include" "$out/$v.c" -o "$out/$v.o"
  if ($LASTEXITCODE) { throw "$v HAL compile" }
  & "$tool-objdump.exe" -t "$out/$v.o" | Select-String 'adc_oneshot_hal_convert$'
  & "$tool-objdump.exe" -dr -j .text.adc_oneshot_hal_convert "$out/$v.o"
}
& "$tool-objdump.exe" -dr -j .text.adc_oneshot_hal_convert "$sdk/lib/libhal.a"
& "$tool-objdump.exe" -r -j .text.adc_oneshot_read "$sdk/lib/libesp_adc.a"
```
