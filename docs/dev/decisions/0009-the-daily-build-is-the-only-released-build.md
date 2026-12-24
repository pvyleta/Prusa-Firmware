# 9. The daily build is the owner's build and the only released one

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

With every option on, the firmware does not fit. Earlier releases shipped an English-only image; since [ADR
19](0019-all-texts-live-in-the-external-flash.md) all languages fit.

## Decision

One configuration, the daily build, is what the owner prints with, what CI tests hardest and what a release ships
(`MK3.5ish_FW_<version>_MULTILANG.hex`): all languages, the new stepper with tone cancelling, the accelerometer
calibration, `FW_SIZE_OPT=1`, and the MMU and farm mode off. Its exact flags are in `.github/workflows/build.yml`.
Resonance calibration belongs in it, not in a separate calibration firmware.

## Consequences

A simulator test that matters runs on the daily build ([ADR 28](0028-a-bug-fix-brings-a-simulator-test.md)). The MMU
stays out ([ADR 21](0021-the-mmu-stays-out-of-the-daily-build.md)).
