# 4. No feature is removed from the firmware just to save flash

- **Status:** Accepted
- **Date:** 2026-12-19
- **Decided by:** Owner

## Context

Flash is the tightest resource. Switches exist to compile out the MMU, farm mode, crash dumps, D-codes and MeatPack
(`MMU_SUPPORT`, `FARM_MODE`, `CRASH_DUMP`, `MEMORY_DCODES`, `MEATPACK`).

## Decision

The owner's words: "don't cripple my firmware". The switches default to ON and stay ON wherever the build fits. Flash
is won by smaller code, tables and compiler flags, and by moving texts to the external flash ([ADR
19](0019-all-texts-live-in-the-external-flash.md)).

## Consequences

The two exceptions the owner chose himself are the MMU and farm mode in the daily build ([ADR
9](0009-the-daily-build-is-the-only-released-build.md)). A size optimisation states what it costs in CPU.
