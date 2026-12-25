# 25. The hotend heater follows the print fan (feed-forward), at half the model's prediction

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

When the print fan changes, the nozzle temperature dips or overshoots by about 4 C before the PID reacts. The owner's
terms: strictly better than stock at every fan step, and safe for printers with a silicone sock.

## Decision

`HOTEND_FAN_FF` adds heater power from the thermal model's fan table, at 0.5 of the predicted loss, capped, and only
with a thermal model calibrated on the printer. It is off by default and on in the daily build.

## Consequences

On the printer the largest error halved at every step. Recalibrate the thermal model after fitting or removing a sock.
No visible print benefit has been shown.
