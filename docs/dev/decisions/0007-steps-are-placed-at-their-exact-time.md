# 7. Steps are placed at their exact time (event stepping)

- **Status:** Accepted; the older variants are deleted by [ADR 24](0024-all-input-shaping-builds-home-on-the-new-stepper.md)
- **Date:** 2026-12-19
- **Decided by:** Owner

## Context

The first new stepper put steps on a 16 kHz grid (62.5 us). Tone cancelling ([ADR
12](0012-tone-cancelling-is-on-by-default-on-x-and-y.md)) shifts single steps by less than that, and the rounding made
new tones at low speed. Dithering only turned them into hiss. `FTS_FINE` timed steps inside the grid below 8 kHz at 63
to 72 % CPU.

## Decision

X and Y each have their own timer compare interrupt in assembly and step from interrupt to interrupt, with no grid
(`FTS_EVENT`, `Firmware/fts_event_avr.h`). Z and E steps are issued from the 1 ms tick.

## Consequences

Timing error is about 1 us rms. The tick must never be held up: a late tick is a 1 ms pause that is heard as a click
(issue 75; the temperature interrupt is masked while the tick runs). No hardware timer is free for E.
