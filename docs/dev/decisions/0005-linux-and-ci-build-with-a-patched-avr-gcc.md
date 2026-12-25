# 5. Linux and CI build with a patched avr-gcc 15.3

- **Status:** Accepted
- **Date:** 2026-12-19
- **Decided by:** Owner

## Context

Upstream builds with avr-gcc 7.3. avr-gcc 15.3 makes the shaping code 12 to 15 % faster and, with `-mrelax
-fno-split-wide-types`, the firmware smaller. Stock 15.3 crashes on `SdBaseFile::open` (GCC bug 129696) and
miscompiles one 16-bit shift (GCC bug 129714).

## Decision

Linux and CI build with avr-gcc 15.3.0 plus the fix for 129696 (`utils/avr-gcc/`), published as a release asset and
pinned by sha256 in `utils/bootstrap.py`. Windows and macOS keep 7.3; no native Windows build is needed.

## Consequences

The shift bug is worked around in `fts_core` (`ev_recip_norm`); a firmware built with a fixed compiler was identical.
Size and timing numbers are only comparable for the same compiler.
