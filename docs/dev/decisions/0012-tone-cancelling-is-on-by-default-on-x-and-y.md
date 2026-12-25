# 12. Tone cancelling is on by default on X and Y, off on Z

- **Status:** Accepted; amended by [ADR 31](0031-z-tone-cancelling-is-on-below-14-mm-s.md)
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

`M594` shifts each step by a table over one electrical period and removes the motor's 2x tone, the loudest tone on Y
near 50 mm/s. The owner asked that it never makes anything louder and that it acts at all speeds, which needed [ADR
7](0007-steps-are-placed-at-their-exact-time.md).

## Decision

Builds with `FTS_HARMONICS` have tone cancelling on for X and Y with the values measured on 0.9 degree OMC motors (X
C99 D171 R0, Y C100 D8 R1). A stored "off" stays off; Settings > Input shaping has the switch. Z cancelling is off by
default (C0): at 16 mm/s the owner heard odd vibrations.

## Consequences

Defaults for stock 1.8 degree motors are untested. The 1x tone cannot be cancelled with fixed values (its best phase
moves along the axis), and a 4x term would gain about 1 dBA; both are in [dead-ends.md](../dead-ends.md).
