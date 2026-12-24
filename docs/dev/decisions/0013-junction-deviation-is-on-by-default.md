# 13. Junction deviation is on by default

- **Status:** Accepted
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

Classic jerk slows curves made of short segments more than needed.

## Decision

The planner uses junction deviation (0.013 mm) with a centripetal cap at joints. `M205 J` changes it in RAM for tests
and `J0` gives stock jerk; there is no menu item. X/Y jerk still applies to starts and stops from rest, and Z and E
jerk at every joint.

## Consequences

About 1.2 KB flash. The slicer profile's time estimate needs `machine_max_junction_deviation`.
