# 1. Input shaping by improving the stock firmware; Klipper is the fallback

- **Status:** Accepted
- **Date:** 2026-12-18
- **Decided by:** Owner

## Context

The owner's MK3S can run Klipper (a working configuration exists) or Prusa's 8-bit firmware. No 8-bit Prusa-Firmware
fork with input shaping was found; the closest relatives (Marlin's FT_MOTION, Prunt) need floats or a 32-bit chip.

## Decision

Input shaping is built into this fork of Prusa-Firmware. The LCD menus, messages and G-code behaviour stay as in stock
unless the owner asked for a change, and a build of `MK3` must print G-code sliced with a stock PrusaSlicer profile.
Klipper stays the fallback.

## Consequences

Everything has to fit 8 KB of RAM, 248 KB of flash and a 16 MHz CPU, so every change states its cost. Faster slicer
settings are an optional extra, never a requirement.
