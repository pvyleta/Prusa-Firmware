# 2. The new stepper sits behind a build option; the default build is stock

- **Status:** Accepted
- **Date:** 2026-12-18
- **Decided by:** Owner

## Context

Other people build this fork for printers nobody here can test, and the simulator tests need a reference to compare
against.

## Decision

The time-sliced stepper (`Firmware/fts_*`) is compiled only with `FTS_STEPPER=ON`. With the option off the firmware is
the stock stepper with the fork's small fixes. New behaviour in general sits behind a build option or is off by
default.

## Consequences

CI builds both and compares their steps on the same G-code. Code shared by both carries `#if`s; [ADR
24](0024-all-input-shaping-builds-home-on-the-new-stepper.md) limits how many variants exist.
