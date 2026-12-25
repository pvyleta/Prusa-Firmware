# 21. The MMU stays out of the daily build

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

With all texts in the external flash the MMU fitted the daily build with 4.2 KB to spare, but not together with the
.bgcode converter ([ADR 23](0023-binary-g-code-is-converted-on-the-printer.md)). The owner has no MMU on this printer,
and the MMU and the accelerometer share pins.

## Decision

The daily build has `MMU_SUPPORT=OFF`. A separate MMU build is made only if someone needs one. The MMU code stays in
the source and its defaults stay ON for other builds.

## Consequences

The MMU code was slimmed without losing a function, but loads and tool changes were never run with a real MMU.
