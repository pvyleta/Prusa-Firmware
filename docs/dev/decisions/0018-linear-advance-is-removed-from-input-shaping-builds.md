# 18. Linear Advance is removed from input shaping builds

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

After [ADR 6](0006-pressure-advance-is-computed-in-the-step-generator.md) the stock Linear Advance code was only used
when shaping was switched off, and cost 2.9 KB.

## Decision

Builds with `FTS_STEPPER` contain no Linear Advance 1.5 and no conversion of Linear Advance 1.0 K values. Pressure
advance always runs on the new stepper; `M960 S0` or the menu's "Shaper off" turns off only the shaping.

## Consequences

MK3S G-code that sends an LA 1.0 K after an LA 1.5 K still works: the first wins, the second is refused. Plain stock
builds keep Linear Advance 1.5 (`LA_STOCK`).
