# 32. Self-tuning X/Y homing is on in the daily build

- **Status:** Accepted
- **Date:** 2026-12-25
- **Decided by:** Owner

## Context

`HOMING_AUTOTUNE` (issue 250) homes X and Y at the speeds of Prusa's MK3.5 and MK4 with a stall threshold the printer
finds itself. On the owner's printer (0.9 degree motors, cold) 40 of 40 homes repeated on each axis, and a home from
60 mm took 1.7 s instead of 2.4 s. It was not tested warm or in a power panic recovery on the printer, and with 1.8
degree motors in the simulator only. It costs 2.5 KB of flash.

## Decision

The daily build has `HOMING_AUTOTUNE=ON`. The option itself stays off by default, so other builds home as before.

## Consequences

The first home of each axis after the update tunes it, about 20 to 30 s, unless a value for the same motor type is
stored. `M924 T` forgets it, and the next home tunes. The simulator compares the homing steps with the stock
firmware on the `FTS_STEPPER` build, since the daily build homes at another speed.
