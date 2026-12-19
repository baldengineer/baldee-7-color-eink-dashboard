# Validate FeatherS3 Neo battery voltage

Act as the validation test engineer for the HA eInk FeatherS3 Neo. Run this
procedure in the project workspace. Report evidence and a recommendation to
the coordinator. Follow AGENTS.md and use the token-saving context meter.
The coordinator owns Git commits and operator communication. You alone own
instrument commands and the bench log. Preserve unrelated work.

## Question and controls

The operator saw **4.04 V on the panel and 4.19 V at BAT**. Determine whether
changing ESP32-S3 ADC attenuation from the Arduino default to 6 dB reduces
the error over 3.30–4.20 V. Treat the observation and any previous
brownout logs as background. Start a new run with independent measurements.

1. Identify the board, installed build, source revision, ADC configuration
   and check-in interval. Read `firmware/HAeInk/HuzzahBattery.h`, the sensor,
   draw and diagnostics paths in `HAeInk.ino`, `DashboardState.h`,
   `NeoOtaPolicy.h` and the Neo build guide. Keep the same board, wiring,
   Wi-Fi workload, 16-sample average, validity checks and GPIO2 divider
   multiplier of 602/160 in both runs. Do not fit a correction in advance.
   At 4.19 V this predicts 1.114 V at GPIO2. The reported 4.04 V implies
   approximately 1.074 V. These are calculated values.
2. A is the installed baseline. B changes only Neo ADC attenuation to
   `ADC_6db`. Check the **installed** Arduino core. On 3.3.11, configure
   `analogSetAttenuation(ADC_6db)` before the first ADC conversion on every
   boot, after verifying no other channel needs the default. The per-pin
   setter alone does not update the calibration handle. Keep HUZZAH32
   unchanged. Exercise both board paths and the battery and OTA policy
   tests offline. Record the exact diff and build identifiers. Keep a
   build-to-source mismatch visible as a limitation of the comparison.
3. Use a private unsynced test copy. Leave production sources, calibration,
   limits, panel guards and persistent settings unchanged. Do not expose
   secrets, private addresses, keys or binaries in logs or Git.

## Establish readiness

- Start with offline checks and read-only identification. Use Tek Intelligence
  Connector (`tek-mcp`) for the Keithley 2450. Consult `find_skills` and
  `get_skill` for the procedure, apply relevant precautions, and validate
  commands for the actual model and command language. Consult the Home
  Assistant skill guide and matching references before HA operations.
- Get current operator confirmation via the coordinator that the 2450 is
  the **only** supply, HI to BAT and LO to GND, battery and USB disconnected,
  and the 3.30–4.20 V sweep is authorized. Confirm the reference instrument
  and sense point. Never infer wiring from a previous session. Never direct
  rewiring under power. If unavailable, complete offline work and report
  exactly what is pending.
- Before any output change, capture identity, terminals, mode, output state,
  setpoint and readback, current limit and compliance, sense mode, active
  scripts, buffer state and any settings you would change. Verify the correct
  device, safe initial voltage, approved current limit and healthy telemetry.
  Do not change terminals, raise limits, switch sense mode, clear buffers,
  reset instruments, run prior dip scripts, or interrupt another job.
  Resolve discrepancies first. Confirm OTA idle, no queued update, no
  display fault or unexpected reset, and a fresh uptime change.
- Deploy only with explicit authorization for this device. Use the existing
  private signed OTA workflow, with a tested recovery path and higher-numbered
  restoration build ready before B. Only update at stable full supply with
  normal power checks and panel rest intervals. Verify build, uptime, OTA
  state and recovery after each update. Never flash during a sweep. If B
  is unavailable, retain any authorized A data and mark B pending.

## Run A, then B

1. Use the same sequence for each build. Start at 4.20 V, descend through
   4.19, 4.10, 4.00, 3.90, 3.80, 3.70, 3.60, 3.50, 3.40 and 3.30 V.
   Return through 3.40, 3.50, 3.60, 3.70 and 4.20 V. If a protection event
   occurs, prioritize recovery. Do not force refreshes or disable the
   low-battery hold. Note observed hold and recovery separately from
   elapsed panel rest time. Never request an update to test OTA eligibility.
2. Check actual setpoint, readback, load and compliance after each change.
   Wait for a stable source and at least 5 s before accepting a new sample.
   Reject in-flight or retained data. Collect three independent, fresh
   check-ins per plateau where feasible. Use distinct uptime or sequence
   values even if the displayed volts repeat. Time out after two missed
   expected check-ins. Preserve incomplete rows with the reason. A full
   run at one-minute intervals needs at least 96 check-ins across A and B.
3. Prefer BAT–GND DMM readings or verified remote sense at BAT during the
   ADC burst. Record time alignment, meter range, resolution and uncertainty.
   Bracket each sample with loaded readbacks where possible. If only local
   two-wire values are available, report a **terminal comparison** and leave
   absolute BAT accuracy unresolved. Keep setpoint, terminal and BAT
   readings separate. Record unsynchronized readings as such.
4. Use MQTT `battery_v` with uptime or equivalent fresh HA diagnostics for
   the sweep. This value is rounded to 0.01 V. The panel samples separately
   before drawing. Capture any observed panel values with refresh times in
   separate fields. Do not count a retained frame as a fresh ADC reading.
5. Stop stepping on compliance, unsafe readback, unexpected reset, panel
   fault, loss of control or missing telemetry. Check actual state before
   retrying an uncertain command. On every exit, restore the verified safe
   starting state and settings when safe, check them by readback, verify
   panel recovery and close only sessions you opened. If restoration is
   unsafe or unconfirmed, notify the coordinator immediately. Restore the
   original firmware behavior after B unless the operator directs otherwise.

## Evidence and decision

Save a dated report and measured CSV, when available, in `docs/measurements/`.
Include timestamp with zone, run, build, attenuation, direction, target,
source readback, BAT reference, reference type, current, compliance, uptime,
reported volts, reset reason, panel observations, validity and notes. Keep
missing fields empty. Separate synthetic checks and historical data from
live measurements.

Compute signed error in mV as 1000 × (reported V − reference V). Compare
matched plateaus by build and direction. Report sample counts, mean bias,
spread, worst absolute error, return-path differences and the 4.19 V result.
Fit reported versus reference voltage with slope and intercept and inspect
residuals for nonlinearity. Check the implications at 3.40 V hold, 3.50 V
recovery and the configured OTA minimum. Distinguish observed transitions
from estimates based on rounded reports.

Pool replicates by plateau before fitting. Use only like-for-like reference
types and matched directions. Account for ±5 mV reporting quantization,
reference accuracy, timing skew and load variation. Do not infer exact
unrounded trip voltages or claim that lead drop is ADC error.

Propose B only if matched data show a reduction in worst-case error beyond
measurement uncertainty, with no new instability or protection regressions.
Use ±50 mV at BAT as a provisional engineering target, report uncertainty
and flag marginal results. This is not a product requirement. Mark missing
comparisons inconclusive. Report the actual final supply and firmware
state, limitations and the next decisive test. Do not ship a calibration
or claim a pass from simulations.
