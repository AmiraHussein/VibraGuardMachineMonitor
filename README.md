# VibraGuard Machine Monitor

ESP32-S3 / ESP-IDF implementation scaffold for the AMIT Course 2 independent project. It implements a 200 Hz MPU-6050 sampler, BME280 temperature monitoring, windowed vibration analysis, and event-driven alarms on a shared I²C bus.

> **Status: firmware implementation scaffold; not built on hardware and not an accepted submission yet.** ESP-IDF **v5.5.6** is the selected target release, based on the official Espressif release and programming guide. The environment used to prepare these files does not have `idf.py`, so compilation and API compatibility remain unverified here. No timing, CPU, stack, queue peak, alarm-latency, or fault-recovery result is claimed. Replace every `NOT MEASURED` field with evidence from your own board before submitting. ([release](https://github.com/espressif/esp-idf/releases/tag/v5.5.6), [ESP32-S3 I²C API guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32s3/api-reference/peripherals/i2c.html))

## Contents

- [Architecture](docs/architecture.png)
- [Timing and measurement evidence](docs/timing-evidence.md)
- [Timing screenshot evidence](docs/timing/README.md)
- [Configuration defaults](sdkconfig.defaults)

![Proposed VibraGuard FreeRTOS architecture](docs/architecture.png)

## Hardware and wiring

| ESP32-S3 DevKitC | MPU-6050 | BME280 | Other |
|---|---|---|---|
| 3V3 | VCC (verify breakout voltage) | VCC (verify breakout voltage) | — |
| GND | GND | GND | Common ground with logic analyzer |
| GPIO 8 (SDA) | SDA | SDA | Shared I²C bus |
| GPIO 9 (SCL) | SCL | SCL | Shared I²C bus |
| GPIO 4 | — | — | Alarm LED through 330 Ω resistor |
| GPIO 5 | — | — | Timing pulse to logic analyzer |

Expected addresses are MPU-6050 `0x68` and BME280 `0x76`; verify module straps and identity registers before integrating tasks. The bus is specified at 100 kHz. Do not connect 5 V logic to ESP32 pins.

## Toolchain and build

The exact course-pinned version was not included in the supplied files. This project targets **ESP-IDF v5.5.6**; use that release for a reproducible build and record the exact `idf.py --version` output from your installed environment. The firmware source is included, but a build must still be run on an ESP-IDF installation:

```powershell
idf.py --version
idf.py set-target esp32s3
idf.py menuconfig
idf.py build
idf.py -p COM<n> flash monitor
```

Before claiming reproducibility, verify `sdkconfig.defaults` and runtime statistics symbols with the installed v5.5.6 `menuconfig`, and capture a successful clean build. The project uses the ESP-IDF v5 I²C master API and FreeRTOS task stacks in bytes. See [FreeRTOS (IDF)](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32s3/api-reference/system/freertos_idf.html) and [Task Watchdog](https://docs.espressif.com/projects/esp-idf/en/v5.5.6/esp32s3/api-reference/system/wdts.html).

## Proposed task design

| Task | Period / trigger | Priority (proposal) | Stack bytes (proposal) | Core |
|---|---|---:|---:|---|
| Accelerometer sampler | 5 ms fixed period | 7 | 4096 | Unpinned |
| Window processor | Queue, 128 samples/window | 6 | 6144 | Unpinned |
| Temperature monitor | 1000 ms | 5 | 4096 | Unpinned |
| Alarm handler | Event group update bit | 8 | 3072 | Unpinned |
| Diagnostics | 10 s | 1 | 5120 | Unpinned |

Priority and stack values in this table match the current source as implementation starting values; they remain unvalidated until response-time analysis and measured stack high-water marks are recorded. ESP-IDF task stack arguments are in bytes. Tasks remain unpinned because no measurement supports affinity; justify any later pinning with per-core load/timing evidence.

The sampler uses `vTaskDelayUntil()` and `pdMS_TO_TICKS()` for fixed-period release. A 1 kHz FreeRTOS tick is proposed to represent 5 ms as five ticks; verify `CONFIG_FREERTOS_HZ` is supported by the exact IDF release and that no other system cost requires a different tick rate. The measured cycle includes bounded bus wait, I²C transaction, mutex release, and sample enqueue, with log calls outside the measured region. GPIO 5 marks that cycle; the in-code timer also includes GPIO call overhead. Firmware jitter is the maximum absolute difference between an observed sampler release and its scheduled release; the log also reports observed minimum and maximum start-to-start periods.

## Queue sizing and synchronization

The 200 Hz sampler produces one sample every 5 ms. A 128-sample window spans `128 × 5 ms = 640 ms`. Proposed sample queue capacity is 256 items (1.28 s of producer traffic), provisioned for a documented 500 ms maximum processor stall plus margin: `ceil(200 samples/s × 0.5 s) + 16 = 116`, rounded up to a power-of-two-ish capacity of 128 would suffice by this assumption; the proposal of 256 doubles that margin. Validate the actual queue peak and run a controlled stall. If the consumer cannot keep up on average, increasing queue depth only delays overflow.

Use one FreeRTOS mutex for every transaction on the shared I²C bus so priority inheritance applies. Lock order is always `I²C mutex → one device transaction → release`; there is no nested lock order. Use a finite, task-appropriate mutex timeout, log timeout after releasing/no lock, and ensure every path releases the mutex. Never hold the bus mutex while sleeping, waiting on a queue, or logging. The sampler queue send is zero-wait; count and log a dropped sample outside the timed section. Event bits retain conditions/readiness/faults; a dedicated `ALARM_UPDATE` event bit wakes the alarm task on set and clear transitions. The queue transfers sample data by value.

## Configuration options

The project Kconfig symbols/defaults are listed here and in [`sdkconfig.defaults`](sdkconfig.defaults). Runtime thresholds are demonstration values only, not machine safety limits.

| Kconfig option | Default | Meaning |
|---|---:|---|
| `CONFIG_VG_ACCEL_PERIOD_MS` | 5 | MPU-6050 sample period |
| `CONFIG_VG_WINDOW_SAMPLES` | 128 | Samples per RMS/peak window |
| `CONFIG_VG_TEMP_PERIOD_MS` | 1000 | BME280 period |
| `CONFIG_VG_SAMPLE_QUEUE_LEN` | 256 | Sample queue capacity |
| `CONFIG_VG_TEMP_HIGH_C` | 45 | Temperature alarm threshold (°C) |
| `CONFIG_VG_TEMP_HYST_C` | 2 | Temperature hysteresis (°C) |
| `CONFIG_VG_VIBRATION_RMS_THRESHOLD_MG` | 200 | RMS alarm threshold (mg) |
| `CONFIG_VG_VIBRATION_HYST_MG` | 50 | Vibration hysteresis (mg) |
| `CONFIG_VG_I2C_LOCK_TIMEOUT_MS` | 2 | Bus mutex acquisition timeout |
| `CONFIG_VG_I2C_TRANSFER_TIMEOUT_MS` | 3 | I²C transaction timeout |
| `CONFIG_VG_SENSOR_READY_TIMEOUT_MS` | 5000 | Startup readiness gate timeout |
| `CONFIG_VG_DIAGNOSTICS_PERIOD_MS` | 10000 | Diagnostics report period |
| `CONFIG_VG_ACCEL_STRESS_ENABLE` | `n` | Deliberate deadline fault switch |
| `CONFIG_VG_ACCEL_STRESS_DELAY_US` | 6000 | Injected delay when stress enabled |

## Timing evidence

See [docs/timing-evidence.md](docs/timing-evidence.md) for the measurement table, acceptance criteria, queue calculation, and screenshot checklist. All measured fields are `NOT MEASURED` because no board captures were provided. Required evidence includes a continuous 10-minute run with every task active, at least 60 s between CPU-stat snapshots, and normal and deliberate deadline-stress logic-analyzer captures with cursors visible.

## RTOS justification (draft, 200–400 words)

VibraGuard combines work with different timing needs on one shared bus. The MPU-6050 must be sampled every 5 ms and each sample must reach processing without allowing a full queue to block the sampler. Temperature only needs a reading every second, while the processor waits for 128 queued samples (a 640 ms window), and the alarm must respond to either sensor condition within 50 ms. A FreeRTOS task per responsibility makes these release rates explicit: the sampler can run periodically, processing can block on a queue, temperature can sleep between readings, the alarm can block on event-group updates, and diagnostics can run at low priority. A priority-inheriting mutex serializes the two I²C clients, and bounded waits make bus contention observable. The architecture also gives us task-level stack high-water marks, queue occupancy, deadline counters, and per-core runtime statistics to investigate whether the design meets its limits.

A single super-loop could serve a simple temperature logger that reads one sensor every few seconds and has no tight response deadline or independent consumer. In this monitor, a blocking sensor transaction or display/diagnostic operation in one loop could delay the next 5 ms sample and alarm handling; avoiding that with hand-written state machines and timers would recreate much of an RTOS scheduler and message-passing system. The RTOS costs RAM for task stacks, queues, and control objects, plus scheduling and synchronization complexity. It does not prove deadlines automatically: bus blocking, task execution time, stack margin, queue peaks, and CPU load still need measurement on the actual board. The numeric claims above are requirements and design periods only; measured results must be added after the 10-minute run.

## AI design review log

**Prompt basis:** Draft a task architecture for the supplied ESP32-S3 VibraGuard requirements: 5 ms MPU-6050 sampling, 1 s BME280 sampling, 128-sample RMS/peak windows, shared I²C mutex, event-group alarms, startup readiness, fault handling, diagnostics, runtime statistics, watchdog, and measured timing. Ask for bounded waits, stack sizes in bytes, queue sizing, tick-rate implications, and review of lock scope. Do not invent hardware evidence.

**Design risks checked:** queue send blocking the deadline task; bus lock held while waiting/logging; binary semaphore used instead of priority-inheriting mutex; infinite waits on critical paths; stack byte/word and milliseconds/ticks confusion; average substituted for worst case; logging inside timed region; estimates misrepresented as measurements.

**Corrections in this package:** propose a zero-wait by-value sample send with a drop counter; one mutex and one documented lock order; bounded bus access; explicit 640 ms window and queue sizing assumption; 1 kHz tick proposal; unpinned tasks absent supporting affinity evidence; separate `NOT MEASURED` evidence table. This is a design review only, not source-code/API review against a pinned IDF version. Validate the implementation and APIs against the exact version and board before claiming completion.

## Limitations and submission gates

This is a prototype learning project, not a calibrated or certified safety device. BME280 temperature is local to the module. Before submission, build the firmware, verify sensors individually, perform normal and fault-injection runs, provide real analyzer screenshots and serial logs, complete every measurement, and record the exact IDF version and board revision.

## Source layout

- `main/vibraguard_app.c`: five FreeRTOS tasks, shared event/queue state, alarm and diagnostics.
- `components/vg_bus`: one I²C master and priority-inheriting mutex, with bounded lock and transfer timeouts.
- `components/vg_mpu6050`: identity check, wake-up, and default ±2 g acceleration reads.
- `components/vg_bme280`: identity/configuration, calibration coefficients, and compensated temperature/pressure/humidity reads.
- `main/Kconfig.projbuild`: ranges, defaults, and help for application configuration.
