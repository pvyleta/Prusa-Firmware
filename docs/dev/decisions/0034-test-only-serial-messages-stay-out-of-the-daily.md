# 34. Test-only serial messages stay out of the daily build

- **Status:** Accepted
- **Date:** 2026-12-25
- **Decided by:** Owner ("little, but don't be too agressive")

## Context

The fork had added serial lines that only its own tests read, and they took flash in the daily build.

## Decision

A line that only a simulator test or a bench script reads goes behind the build option `TEST_LOG`, off by default and
in the daily build, on in the simulator tests. The trim is light: errors, answers to commands and lines that help when
something goes wrong stay, such as the homing's "tuned" and "touches differ".

## Consequences

Bench scripts that read these lines need a build with `-DTEST_LOG=ON`. Data the firmware itself needs is not a log:
the marks of the Z lift in the power panic record are written in every build.
