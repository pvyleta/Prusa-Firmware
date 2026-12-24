# 14. G2/G3 arcs are cut by chord error, limited by what the CPU can plan

- **Status:** Accepted
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

Stock cuts arcs into 1 mm pieces. The owner asked for arcs slightly better than the slicer's, with no quality loss and
never slowed by the CPU.

## Decision

Piece length follows a chord error of 0.005 mm and grows, up to 0.013 mm, only where the planner could not keep up
(above about 140 pieces a second on the new stepper, 120 on stock). `M214 E` changes it in RAM; `E0` is stock.

## Consequences

The length depends only on feed rate and acceleration, so a print resumed after a power panic cuts the same arc the
same way. Longer pieces (`M214 P1.5`) were ruled out by the owner.
