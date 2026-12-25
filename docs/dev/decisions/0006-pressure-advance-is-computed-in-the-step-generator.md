# 6. Pressure advance is computed in the step generator, not ported from Linear Advance 1.5

- **Status:** Accepted; amended by [ADR 18](0018-linear-advance-is-removed-from-input-shaping-builds.md)
- **Date:** 2026-12-19
- **Decided by:** Owner and assistant

## Context

Linear Advance 1.5 is a separate E interrupt timed between the stock stepper's step events. It does not fit a
generator that works in 1 ms ticks.

## Decision

On the new stepper `M900 K` is Klipper-style pressure advance: K times the E speed, smoothed over 40 ms. The unit is
the same as in Linear Advance 1.5, so K values carry over. `M572 S` (the MK3.5's command) sets the same K, and `M572
W` the smoothing window (a triangle, as on the MK3.5).

## Consequences

Every axis is delayed by at least 20 ms. With K 0 it costs nothing.
