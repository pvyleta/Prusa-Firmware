# 23. Binary G-code is converted on the printer

- **Status:** Accepted
- **Date:** 2026-12-24
- **Decided by:** Owner

## Context

The MK3.5 profile writes .bgcode by default. Printing it directly needs a 4 KB decompression window; the printer has
about 1.3 KB of RAM free while printing.

## Decision

Regular G-code stays the recommendation. Picking a .bgcode file in the SD menu offers Convert and print, Convert only
and Cancel, asks for missing filament first, shows progress, minutes left, filament and temperatures, writes a .gcode
file and deletes the .bgcode (`BGCODE`, `M1100`). The converter borrows the RAM of things that are idle while it runs.

## Consequences

About 20 s per MB on a fast card. Static RAM added to the daily build can break the converter: read the RAM rule in
[flash-and-ram.md](../flash-and-ram.md). Only what PrusaSlicer writes is supported (heatshrink 12/4, MeatPack).
