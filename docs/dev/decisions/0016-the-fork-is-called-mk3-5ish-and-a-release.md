# 16. The fork is called MK3.5ish and a release has one firmware

- **Status:** Accepted
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

The fork was called MK3Steroids, then MK3S PRO; a first 3.15.0 release under the second name was deleted.

## Decision

The fork is "MK3.5ish" and the printer reports "Prusa i3 MK3.5ish" (17 characters, the size of the name slot; older
stored names are renamed at start). The repository stays `pvyleta/Prusa-Firmware`. A release holds one firmware, the
daily build, and no slicer profile. Release notes are a short product description for users: what they get, not how it
works, with the test status in the passive ("tested on an MK3S with 0.9 degree motors", "simulator").

## Consequences

How a release is cut: [release.md](../release.md).
