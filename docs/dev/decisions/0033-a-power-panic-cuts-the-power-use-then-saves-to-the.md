# 33. A power panic cuts the power use, then saves to the external flash, then lifts

- **Status:** Accepted; tested on the printer 2026-12-25 (issue 266)
- **Date:** 2026-12-25
- **Decided by:** Owner ("both saving the stuff faster as well as immediately turning off things that take power")

## Context

On the owner's supply the processor lives 20 to 57 ms after the warning. The stock handler retracts and lifts first
and writes up to about 260 bytes to the EEPROM at 3.4 ms each: about 1 s.

## Decision

`FAST_POWER_PANIC`, on in the daily build: heaters, fans, X/Y/E motors and backlight off at once; the state into an
erased sector of the external flash (two page writes); then the lift, its progress noted, and the retract. The next
start copies the record to the stock EEPROM places, so the recovery is the stock one.

## Consequences

If the power ends before the nozzle is clear, the recovery heats it before it lifts, not to pull the print off. The
EEPROM is written at the next start instead. No work during a print, one flash erase per power failure. If the sector cannot be
erased, the nozzle lifts first, then the state goes to the EEPROM (about 1 s), and the retract comes last.
