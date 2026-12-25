# 35. The printer is not backed up before flashing

- **Status:** Accepted
- **Date:** 2026-12-25
- **Decided by:** Owner (said several times)

## Context

The notes for printer sessions told agents to back up the printer before each flash, so every session did it again,
although the owner had said not to.

## Decision

Neither the two flash chips nor the EEPROM are backed up before flashing, unless the owner asks for it.

## Consequences

Going back to an older firmware means flashing its hex, and only when the owner asks. A test that changes a stored
value reads that value first and prints it, instead of pointing to a backup.
