# 29. Sound is judged as people hear it

- **Status:** Accepted
- **Date:** 2026-12-24
- **Decided by:** Owner

## Context

Sound tests reported total level in dB. A tone can stand out, or a change can sound worse, at the same level.

## Decision

Every sound measurement is judged as the ear perceives it: loudness (sone, or at least A-weighting) together with
tonality and roughness, and the spectrum of prominent tones, not a raw level alone.

## Consequences

Older dB numbers in [printer-results.md](../printer-results.md) are relative levels from one microphone position and
compare only within one session.
