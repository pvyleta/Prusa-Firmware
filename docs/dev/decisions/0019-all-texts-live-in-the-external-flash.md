# 19. All texts live in the external flash, in every language

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

LCD texts took about a tenth of the main flash, and each language switch copied a catalog into a reserve in it.

## Decision

On printers with external flash every LCD text is read from it when shown; only the language selection and the texts a
host parses are built in. A MULTILANG hex carries firmware and catalogs, and the catalogs carry the firmware's
signature: if they do not match, the menus say so ("either it works or it doesn't"). The language survives firmware
updates. Every new or changed LCD text is translated into all languages in the same pull request, and all languages
are in one menu list. Diagnostic serial texts and the LCD font moved there too (`XFLASH_DATA`, with the firmware's own
small `printf`).

## Consequences

Flashing only the main chip leaves nearly all texts missing, including "Recover print?"; the owner accepts that. Texts
printed in a fault or from an interrupt stay built in. How to use texts in code:
[flash-and-ram.md](../flash-and-ram.md).
