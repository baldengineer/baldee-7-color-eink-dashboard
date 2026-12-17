# Provisional 3.7 V battery profile

The dashboard drew **4.70 mA at idle**, or **112.8 mAh/day**, during the
December 16 knock test. At one screen refresh and one network check-in
every 15 minutes, budget **137 mAh/day** before extra timer wakes or retries.
Checking in every minute raises that to **219 mAh/day** with the same screen
schedule. Both examples include ten repeats of the two knock groups below.

These figures apply at the 3.7 V battery input. The [Uno power budget](POWER-BUDGET.md)
uses a different supply path. The controller revision and build flags were
not recorded with this trace.

## Measured events

Time starts at power-on. The mean and peak are measured currents across
each window. The last column subtracts the idle charge already budgeted for
that time.

| Event | Seconds | Mean mA | Sampled peak mA | Total mAh | Extra mAh |
| --- | ---: | ---: | ---: | ---: | ---: |
| Power-on including startup activity | 0–5.00 | 54.2 | 134.8 | 0.0752 | 0.0687 |
| Screen refresh | 36.24–50.60 | 51.5 | 93.4 | 0.2055 | 0.1868 |
| Likely Wi-Fi/MQTT check-in | 60.25–63.23 | 78.2 | 137.9 | 0.0648 | 0.0609 |
| Knocks A | 80.09–80.93 | 53.1 | 93.2 | 0.0123 | 0.0112 |
| Knocks B, three current bursts | 86.96–89.60 | 49.3 | 94.7 | 0.0361 | 0.0327 |

The operator identified the screen refresh and both knock groups. Similar
bursts recur about once a minute in the preceding run, supporting the
network label. No protocol log confirms it. Neither knock group includes
a visible redraw. Charge another 0.1868 mAh for each additional frame that
actually completes. Count startup once per cold start and omit any network
check-in already covered by that window.

## Daily budget

Use the [15-minute snapshot schedule](home-assistant/eink-snapshot.yaml)
and the [firmware check-in interval](firmware/HAeInk/PowerConfig.h).
These examples assume steady operation with 96 fresh frames, no extra
manual frames and no cold starts.

| Contribution in mAh/day | 15-minute check-ins | 1-minute check-ins |
| --- | ---: | ---: |
| Idle for 24 hours | 112.81 | 112.81 |
| 96 screen refreshes | 17.93 | 17.93 |
| 96 or 1,440 network check-ins | 5.85 | 87.73 |
| 10 repeats of A and B together | 0.44 | 0.44 |
| **Total using unrounded event costs** | **137.03** | **218.91** |
| **Average current in mA** | **5.71** | **9.12** |

The [Movement check](firmware/HAeInk/Movement.h) and
[Thermo sampling](firmware/HAeInk/HAeInk.ino) can wake the board separately.
The preceding run had a different idle current (3.63 mA). Its last nine
minutes contained 18 short bursts averaging 0.00673 mAh above that baseline.
If one or two similar wakes occur separately each minute, add **9.7 or
19.4 mAh/day**. Count only wakes outside the modeled events. Measure a
complete 15-minute cycle on the intended build to resolve this uncertainty.

## Trace and calculation

The local capture is `2026-12-16-bald2450-defbuffer1-knocks` in
`docs/measurements/`. The 2450 clock was ahead of the host. Use buffer
indices 22,273–23,628 and elapsed time in the annotated CSV. It records
each event's extra charge on the last row of its window.

The idle estimate is the median of samples below 10 mA. Each event spans
the quiet samples bracketing its excursions above 10 mA, joining adjacent
bursts less than 0.14 s apart. Integrate by trapezoids using the recorded
time deltas, then divide mA·s by 3,600. The 95.985 s capture accounts for
0.48345 mAh outside the logging pause at 30.407–32.424 s. Interpolating
between the two idle readings across that gap gives **0.48610 mAh** for
the run. The pause could hide activity. At roughly 69 ms per sample, the
reported peaks can also miss short transients.
