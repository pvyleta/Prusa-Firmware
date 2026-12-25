# 22. From upstream's open pull requests only two were taken

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

All open and closed-unmerged pull requests of prusa3d/Prusa-Firmware since 2020 were triaged.

## Decision

Ported: the NaN check in the thermal model (4912) and the load and unload menus when the filament sensor is in error
(4834). The owner's word on the others: skip the rest; they are not offered again.

## Consequences

The owner does not expect further upstream releases for the MK3, so easy upstream merges are not a design goal.
