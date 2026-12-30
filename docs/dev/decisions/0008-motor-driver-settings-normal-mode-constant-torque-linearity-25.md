# 8. Motor driver settings: normal mode, constant-torque linearity 25, currents X16 Y20

- **Status:** Accepted; the run currents are amended by [ADR 38](0038-y-runs-at-current-22.md) (Y) and
  [ADR 39](0039-x-runs-at-current-18.md) (X)
- **Date:** 2026-12-19
- **Decided by:** Owner

## Context

The owner's printer has 0.9 degree motors on X, Y and E. Sound and crash detection were measured for linearity
correction, chopper settings, currents and stealthChop ([printer-results.md](../printer-results.md)).

## Decision

X/Y run in normal mode (spreadCycle), with the fork's constant-torque linearity variant at 25 and chopper 2 2 0 2.
Default run currents for 0.9 degree motors are X 16, Y 20; crash detection uses thresholds X -5, Y -3 from 35 mm/s. Z
keeps current 30 and normal mode.

## Consequences

Not done, on the owner's word: more current at speed (issue 19, closed), stealthChop on Z (precision), a higher Z
current (it is tuned for the crash stop). These are in [dead-ends.md](../dead-ends.md).
