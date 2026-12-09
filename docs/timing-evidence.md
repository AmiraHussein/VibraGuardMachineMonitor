# Timing and runtime evidence

## Status

**NOT RUN — no VibraGuard firmware, ESP32-S3 hardware capture, serial log, or logic-analyzer screenshots were supplied.** The values below are intentionally unclaimed. Do not use design estimates as observed results. Capture raw serial output and native PulseView `.sr` sessions; record board/revision, exact `idf.py --version`, source revision, configuration, operator, and start/end time.

The firmware's `jitter_abs_max_us` is the maximum absolute difference between the observed release time and the fixed-period scheduled release. It also reports observed minimum and maximum start-to-start periods. GPIO 5 is high for the sampler cycle, including bus acquisition/transaction and zero-wait queue send. The in-code cycle timer includes GPIO write overhead before the rising edge and after the falling edge, while the analyzer pulse width excludes those small edge-call portions.

## Normal run: all tasks active, faults disabled, at least 10 continuous minutes

| Measure | Requirement / method | Measured result |
|---|---|---|
| Board, revision, firmware commit | Record exact identifiers | NOT MEASURED |
| ESP-IDF version | Exact `idf.py --version` | NOT MEASURED |
| Run duration | ≥600 s continuous | NOT MEASURED |
| Sampler period | 5 ms fixed period; report min/max and distribution | NOT MEASURED |
| Sampler WCET | Worst cycle duration; no log in timed region | NOT MEASURED |
| Jitter | State definition and observed min/max or peak-to-peak | NOT MEASURED |
| Missed deadlines | Count; acceptance is 0 | NOT MEASURED |
| Dropped samples | Count; acceptance is 0 | NOT MEASURED |
| Window compute time | Worst-case processing time per 128-sample window | NOT MEASURED |
| Alarm response: vibration | Event set to GPIO 4 response; ≤50 ms | NOT MEASURED |
| Alarm response: temperature | Event set to GPIO 4 response; ≤50 ms | NOT MEASURED |
| CPU load, core 0 | Idle-task runtime delta over ≥60 s | NOT MEASURED |
| CPU load, core 1 | Idle-task runtime delta over ≥60 s | NOT MEASURED |
| Queue capacity / peak / drops | Proposed capacity 256; `uxQueueMessagesWaiting` peak | NOT MEASURED |
| Stack free: sampler | Bytes and % of allocated stack | NOT MEASURED |
| Stack free: processor | Bytes and % of allocated stack | NOT MEASURED |
| Stack free: temperature | Bytes and % of allocated stack | NOT MEASURED |
| Stack free: alarm | Bytes and % of allocated stack | NOT MEASURED |
| Stack free: diagnostics | Bytes and % of allocated stack | NOT MEASURED |
| Watchdog/stack-overflow messages | None in normal run | NOT MEASURED |

Acceptance requires every task to retain ≥25% stack free at measured high-water mark, 0 missed sampler deadlines, 0 dropped samples, and no watchdog/overflow report. Report worst-case values, not averages alone.

## Queue sizing and controlled consumer stall

Producer rate is `1 / 0.005 s = 200 samples/s`. A 500 ms processor stall yields `200 × 0.5 = 100` samples. Adding 16 slots margin gives 116; proposed capacity 256 leaves additional margin. This is a design calculation, not a measured result. Induce a known 500 ms stall, report peak occupancy and drops, then run an undersized queue as a separate fault experiment to prove overflow detection. Restore normal configuration and repeat the acceptance run.

| Stall / queue result | Value |
|---|---|
| Configured stall duration and method | NOT MEASURED |
| Queue capacity actually built | NOT MEASURED |
| Peak fill | NOT MEASURED |
| Drop count | NOT MEASURED |
| Undersized queue fault detected | NOT MEASURED |

## Logic-analyzer captures

Connect analyzer ground to board ground. Capture GPIO 5 sampler pulse at a sample rate adequate for sub-millisecond resolution. Define whether the pulse marks the whole cycle or only bus/compute section and keep that definition consistent with the table above.

| Capture | Required visible evidence | File |
|---|---|---|
| Normal operation | ≥20 periods; cursor period near 5 ms; pulse width/WCET below deadline; jitter visible | `timing/normal-operation.png` (not supplied) |
| Deliberate stress | Known injected delay; missed-deadline counter and pulse/cursor evidence show detection | `timing/deadline-stress.png` (not supplied) |

Do not create illustrative waveforms and label them as hardware screenshots. See [`timing/README.md`](timing/README.md) for capture recording details.

## Fault handling and recovery

| Fault test | Required observation | Result |
|---|---|---|
| MPU-6050 disconnected | `esp_err_to_name()` logged, SENSOR_FAULT set, no reboot, other tasks continue | NOT MEASURED |
| BME280 disconnected | Same; temperature task continues retrying with bounded bus access | NOT MEASURED |
| Sensor reconnected | Recovery behavior and readiness/fault-bit transitions recorded | NOT MEASURED |
| I²C mutex timeout | Visible timeout log, lock released on all paths | NOT MEASURED |
| Queue full | Drop counted/logged; sampler does not wait | NOT MEASURED |
| Startup sensor readiness timeout | Exact missing ready bit logged | NOT MEASURED |

## Raw log and run metadata

Attach the unedited 10-minute serial log under `docs/timing/` and fill in: capture date/time (Africa/Cairo), operator, board revision, commit hash, ESP-IDF version, Kconfig values, analyzer model/sample rate, normal run duration, and deliberate stress method. No raw capture was included with the provided materials.
