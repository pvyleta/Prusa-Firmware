# 31. Z tone cancelling is on by default, below 14 mm/s

- **Status:** Accepted
- **Date:** 2026-12-25
- **Decided by:** Owner

## Context

[ADR 12](0012-tone-cancelling-is-on-by-default-on-x-and-y.md) left Z cancelling off, as the owner heard odd vibrations
at 16 mm/s. Slicer profiles for the stock MK3S limit Z to 12 mm/s, its loudest speed, and homing obeys that ([ADR
15](0015-z-moves-at-up-to-16-mm-s-and.md)). Measured as heard (issue 139), `C200 D180` makes homing at 12 mm/s 0.42
times as loud, but 1.14 times at 16, where none of 14 other settings beat off. A weak setting without a speed limit
(`C50`) was the alternative: plain Z moves 0.82 times as loud at 12, 1.03 at 16.

## Decision

`M594 Z` defaults to `C200 D180 R0` with the speed limit `H14`: full strength below 14 mm/s, faded out above.

## Consequences

Only Z moves that pass 14 mm/s fade; at 200 mm/s² they are about 1 mm or longer, so layer changes never do. A printer
that has stored `C0` with `M500` keeps Z off. The limit itself is not stored: `M594 Z H` lasts until a reset.
