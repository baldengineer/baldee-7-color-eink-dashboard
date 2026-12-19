# FeatherS3 Neo ADC driver A/B test

December 19, 2026 · Central time · [Earlier investigation](neo-adc-investigation.md)

**The channel-release fix cleared the ADC selection after every conversion.
The first-sample step and the roughly 140 mV shortfall remained.** Both
builds reported 4.06 V at every check-in. Neither reproduced the previous
2.92–2.93 V readings or a null, so this run cannot establish whether the
fix prevents those events.

## What changed

The same Neo ran both private builds at a user-confirmed Keithley setting of
4.20 V on BAT, with the ground secured and USB disconnected. The trace
recorded VBUS low throughout. There was no simultaneous meter readback or
scope capture at the board, so comparisons with 4.20 V use the **setpoint**.

Both builds used the build 17 sources from `274d58f`, Arduino-ESP32 3.3.11,
the default attenuation (code 3), 12-bit ADC1 channel 1 on GPIO2 and
60-second check-ins. Both retained the 1 ms delay requests, acceptance
limits, low-battery latch, 3.600 V OTA minimum and 180 s panel rest.
The staged sources differed only by one call in the oneshot HAL.
The compiler also received a different build number for each image.

| Build | Conversion path | Signed image bytes | Confirmed |
| --- | --- | ---: | --- |
| 18 · A | ESP-IDF 5.5.5 conversion with trace | 1,219,568 | 01:22:44 |
| 19 · B | A plus [Espressif’s channel release](https://github.com/espressif/esp-idf/commit/01c218f235e97928c71902d8ad1583afe7f7677f) | 1,219,600 | 01:30:46 |
| 20 · restore | Original build 17 sources, stock core and HAL, trace removed | 1,212,656 | 01:38:45 |

The two diagnostic images linked local copies of the ADC wrapper and
conversion code. The linked conversion routine measured 206 bytes in A
and 244 in B. In B, `adc_oneshot_ll_disable_channel(hal->unit)` runs
before returning from conversion. The installed Arduino package was left
unchanged.

The common wrapper mapped the pin, verified ownership and used the original
handles for one raw read and calibration of that same result. A checksummed
4,556-byte RTC buffer held up to ten bursts, including timings, statuses,
pad masks, caller, wake, frame, result and latch state. The next non-retained
MQTT diagnostic carried the buffered records. Successful OTA restarts
discard unsent records. The counts below cover recovered bursts and
exclude the OTA power checks that occurred after the last publication.

## Live comparison

Before A, all 39 captured build 17 diagnostics reported 4.06 V. The two
arms ran consecutively on the same board, with no change to the setup.

Each arm returned nine diagnostic packets and 17 complete bursts. Each
burst contained 16 conversions. Burst sequence numbers were contiguous
from 1 through 17 in each arm. Both arms recorded two bursts after the
initial light sleep and 15 on separate successful deep-sleep restores.

| Measured quantity | A · current | B · release |
| --- | ---: | ---: |
| First to last packet | 01:22:44–01:30:12 | 01:30:46–01:38:11 |
| Channel selected after conversion | 272/272 | 0/272 |
| Median raw count, sample 1 / samples 2–16 | 1,310 / 1,287 | 1,309 / 1,287 |
| Median calibrated mV, sample 1 / samples 2–16 | 1,097 / 1,078 | 1,096 / 1,078 |
| Median battery estimate across bursts | 4.06091 V | 4.05997 V |
| Range across bursts | 4.05950–4.06256 V | 4.05880–4.06232 V |
| Rejected bursts / low-latch entries | 0 / 0 | 0 / 0 |
| Median conversion time / start-to-start interval | 52 µs / 1,000 µs | 52 µs / 1,000 µs |

The first conversion after each OTA boot began with
`SENS_SAR1_EN_PAD = 2` (GPIO2 selected). Build A showed mask 2 before and
after every read. B ended that first read at 0. All 271 remaining B reads
began and ended at 0, including the first conversion of every deep resume.
These are digital selection states. No GPIO2 voltage waveform was acquired.

### Sample 1 versus samples 2–16

In **all 34 bursts**, the first calibrated reading exceeded every later
reading in the burst. For each burst, subtract the median of samples 2–16
from sample 1. The table gives the median of these paired differences.
The raw count and calibrated mV differences use the same conversions.

| Caller | Bursts per arm | A counts | B counts | A mV | B mV |
| --- | ---: | ---: | ---: | ---: | ---: |
| Periodic, radio off | 7 | +22 | +22 | +18 | +18 |
| Pre-draw, radio off | 1 | +24 | +22 | +19 | +18 |
| MQTT, associated | 9 | +22 | +21 | +19 | +17 |
| All | 17 | +22 | +22 | +19 | +18 |

The median at each position from 2 through 16 was 1,078 mV in both
builds. The paired mV differences ranged from +17 to +19 on A and +9 to
+19 on B. The +9 mV case was B's first MQTT burst on the initial boot.
Even the lowest individual sample in either arm was 1,076 mV.
For comparison, the [acceptance bounds](neo-adc-investigation.md#why-the-filter-accepts-292-v)
require **every** sample producing a 2.92 V report to be at most 851 mV.

### Around the first ordinary refresh

Burst 8 fed the frame on wake 8 in both arms. Times below use the
firmware's elapsed time since successful frame completion. The wake
counter includes wakes without a battery read.

| Event | A | B |
| --- | --- | --- |
| Refresh completed | 01:25:48 | 01:33:51 |
| Next wake, MQTT | +22.437 s, 4.0619 V | +19.432 s, 4.0607 V |
| Second wake, periodic | +43.843 s, 4.0602 V | +43.826 s, 4.0597 V |
| Final captured burst, MQTT | +265.225 s, 4.0607 V | +260.996 s, 4.0588 V |

Offline replay of the actual readings reproduced all 34 battery results
and latch decisions. All 18 MQTT fields matched the corresponding rounded
results. No driver errors, trace drops, invalid RTC records, duplicate
bursts or display faults were observed. The trace does not cover the
first few seconds after a frame in this run.

## Deployment and next test

The three signed updates used the normal Home Assistant queue. The first
waited through multiple panel-rest deferrals before installation. The
3.600 V threshold stayed in force. Build 20 restored the uninstrumented
baseline, and its diagnostic no longer contained the trace. A normal
dashboard refresh completed at 01:41:51. All five captured build 20
diagnostics reported 4.06 V without a display fault. The OTA queue
returned to idle and the temporary listeners and recorder were stopped.

Keep the production voltage calculation and protection thresholds unchanged.
The first-sample step persisted after channel release, so sustained
selection alone cannot explain it. Loading during each conversion
remains possible. Investigating the intermittent fault still requires
a longer run that catches an excursion with synchronized local
BAT, GPIO2 and ground measurements. A fixed offset or dropping sample 1
would leave a coherent low burst unexplained.
