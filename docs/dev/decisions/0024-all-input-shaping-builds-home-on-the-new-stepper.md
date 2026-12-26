# 24. All input shaping builds home and probe on the new stepper; the stock firmware stays as the reference

- **Status:** Accepted; landed with pull request 256 on 2026-12-25 (power panic passed on the printer with `FAST_POWER_PANIC` and a cold nozzle, issue 266)
- **Date:** 2026-12-24
- **Decided by:** Owner

## Context

Homing, probing, calibration and power panic still ran on the stock stepper inside input shaping builds, with a
hand-over at standstill. Two steppers in one image cost about 3.7 KB and three variants of the new one (grid,
`FTS_FINE`, event) had to be kept working.

## Decision

`FTS_STEPPER` alone means the event stepper with homing, probing and power panic moves on it. The grid stepper,
`FTS_FINE`, the hand-over code and the options `FTS_EVENT`, `FTS_FINE` and `FTS_HOMING` are deleted. The plain stock
firmware (`FTS_STEPPER=OFF`) stays buildable as the default, for other printers and as the reference of the simulator
tests.

## Consequences

Deleting the stock stepper from the source was offered and declined; do not propose it again unasked. StallGuard
behaviour cannot be trusted to the simulator, so homing changes need the printer.
