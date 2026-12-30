# 38. Y runs at current 22 by default

- **Status:** Accepted; amends [ADR 8](0008-motor-driver-settings-normal-mode-constant-torque-linearity-25.md)
- **Date:** 2026-12-30
- **Decided by:** Owner

## Context

A print on a hot bed shifted about 17 mm in Y after a day of printing, and crash detection did not notice (issue 315).
The cause is not proven; the owner suspects the hot motor. A limit of Y to 200 mm/s was offered as well.

## Decision

`FTS_STEPPER` builds of the MK3S have a default Y run current of 22 instead of 20. The hold current (20), the crash
threshold (-3) and the speed limits stay.

## Consequences

By calculation 9 % more force up to 150 mm/s, 6 % at 200, 2 % at 300, and 20 % more heat in the windings. Crash
detection on Y gets a little less sensitive; not measured at 22. A value stored from the menu wins over the default.
