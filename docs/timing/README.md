# Logic-analyzer screenshots and raw evidence

No VibraGuard hardware screenshots or raw captures were supplied. This folder intentionally contains no synthetic screenshots.

Add these original artifacts after measuring on your own ESP32-S3:

- `normal-operation.png`: PulseView screenshot with GPIO 5 sampler trace, at least 20 cycles, cursors showing period and pulse width, scale/sample rate, and channel labels.
- `deadline-stress.png`: screenshot of the controlled stress injection with cursors showing the disturbed period/pulse and matching missed-deadline counter from the serial log.
- `normal-operation.sr` and `deadline-stress.sr`: native PulseView sessions, if available.
- `normal-run.txt`: unedited serial log from the 10-minute normal run.

Record board, firmware commit, exact ESP-IDF version, config, date/time, analyzer/sample rate, cursor values, and stress method in [`../timing-evidence.md`](../timing-evidence.md). Do not submit generated diagrams or simulated traces as measurement evidence.
