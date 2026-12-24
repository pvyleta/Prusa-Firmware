# 26. Safety and fault texts and EEPROM defaults stay in the main flash

- **Status:** Accepted
- **Date:** 2026-12-24
- **Decided by:** Owner and assistant

## Context

Moving data to the external flash saves main flash, but that chip can be stale or unflashed.

## Decision

Texts a host parses (`ok`, errors, `M115`, `//action:`), everything printed in a kill, thermal or crash path or after
an error start, and the EEPROM defaults stay built in. External data is never read from an interrupt or a fault path.
`-ffinite-math-only` is not used: NaN carries meaning in the thermal model checks and mesh levelling.

## Consequences

About 7.5 KB of strings remain in the main flash on purpose.
