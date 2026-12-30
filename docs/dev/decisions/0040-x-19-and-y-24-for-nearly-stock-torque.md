# 40. X runs at 19 and Y at 24, for about 5 % less torque than stock motors

- **Status:** Accepted; amends [ADR 8](0008-motor-driver-settings-normal-mode-constant-torque-linearity-25.md)
- **Date:** 2026-12-30
- **Decided by:** Owner

## Context

The owner's 0.9 degree motors give about 18 % less torque per ampere than the stock ones. After a Y layer shift (issue
315) the currents went up to Y 22 ([ADR 38](0038-y-runs-at-current-22.md)) and X 18
([ADR 39](0039-x-runs-at-current-18.md)). The owner then asked for about 5 % less torque than stock Prusa.

## Decision

`FTS_STEPPER` builds of the MK3S have default run currents X 19 and Y 24. Hold currents (16, 20), crash thresholds
(-5, -3) and homing (own current) stay. The E default stays at 30: 5 % below stock would need about 570 mA.

## Consequences

By calculation X is 4 % and Y 3 % below a stock MK3S, X up to 200 mm/s and Y up to 170, where 24 V becomes the limit.
Crash detection on Y probably misses most hits until thresholds -4 and -5 are tested at 24 (issue 318); the owner
accepted that. A value stored from the menu wins over the default.
