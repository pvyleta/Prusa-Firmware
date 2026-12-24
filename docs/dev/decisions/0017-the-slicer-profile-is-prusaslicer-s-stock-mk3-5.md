# 17. The slicer profile is PrusaSlicer's stock MK3.5 profile; G-code for MK3S and MK3.5 both print

- **Status:** Accepted
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

The fork had its own PrusaSlicer bundle, which nobody else would keep up to date. The owner's printer is shared:
people bring SD cards sliced for the MK3S and for the MK3.5.

## Decision

The recommended profile is PrusaSlicer's own MK3.5 profile with binary G-code unticked. On input shaping builds the
firmware accepts what that profile sends: the printer check `M862.3` passes for MK3, MK3S and MK3.5, `M555` and `G29
P1/P3/A` level the print area, `M572` sets pressure advance, `M486` cancels objects. The fork's own shaper command is
`M960`; `M593` (the MK3.5's syntax) is accepted and ignored.

## Consequences

The values stored on the printer win over what an MK3.5 file asks for. Older text that says M593 means M960. `M201` is
capped at 4000 and `M203` X/Y at 300 on these builds.
