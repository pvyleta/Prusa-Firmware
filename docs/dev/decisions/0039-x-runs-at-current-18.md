# 39. X runs at current 18 by default, E stays at 30

- **Status:** Accepted; amends [ADR 8](0008-motor-driver-settings-normal-mode-constant-torque-linearity-25.md)
- **Date:** 2026-12-30
- **Decided by:** Owner (more current on E and likely X); the values were worked out for it

## Context

After the Y shift ([ADR 38](0038-y-runs-at-current-22.md)) and extruder clicks on the purge line the owner found the
currents too small. Prusa's MK3.5 firmware settings come to iRun X 17, Y 21, E 29 with the same 0.22 ohm sense
resistors. X itself never shifted.

## Decision

`FTS_STEPPER` builds of the MK3S have a default X run current of 18 instead of 16. The hold current (16), the crash
threshold (-5) and homing (own current) stay. The E default is already 30 and stays; only a lower stored value needs raising.

## Consequences

By calculation X gets 12 % more force up to 200 mm/s, 5 % at 300, and 25 % more heat in the windings. Crash detection
on X gets a little less sensitive; not measured at 18. A value stored from the menu wins over the default.
