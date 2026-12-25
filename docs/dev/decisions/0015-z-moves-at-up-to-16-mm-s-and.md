# 15. Z moves at up to 16 mm/s, and homing respects M203

- **Status:** Accepted
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

Z was loudest at its old limit of 12 mm/s. On the printer Z lost no steps up to 28 mm/s.

## Decision

The Z feed rate limit and the homing descent are 16 mm/s. The slow touch, the probe speed and Calibrate Z keep their
stock speeds. Homing never goes faster than a lower `M203 Z` (the stock profile sends 12): "we don't do it for
acceleration either".

## Consequences

G80 lifts, pause and filament change lifts are faster too.
