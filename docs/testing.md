---
title: How it is tested
---

# How it is tested

[Home](index.md)

The firmware runs on an 8-bit chip with 8 KB of RAM, and a stepper bug can crash a print head into
the bed. So every change goes through three levels before it reaches a printer:

1. **Host tests** (`prototype/input_shaping/ci/proto_tests.sh`, seconds): the generator, shapers and step
   timing as C on a PC, plus the AVR code in simavr, checked step by step against the host model, with
   CPU-time limits.
2. **MK404** (`prototype/input_shaping/ci/sim_tests.py`, minutes): the whole firmware on a simulated Einsy.
   It compares stock against every new-stepper build: same steps on a real PrusaSlicer print, homing
   between print moves, crash detection and recovery, power panic resume, EEPROM settings, menus,
   SD sorting, stack depth and flash size.
3. **The printer**: only what the pages call *on the printer* ran on real hardware.

Both 1 and 2 run on every pull request (`.github/workflows/sim-tests.yml`), and an automated review
checks every pull request against the rules in `.github/claude-review/rules.md` (safety checks are never
weakened, new behaviour is off by default, EEPROM addresses never move).
