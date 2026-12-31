---
title: Crash detection tuning
---

# Crash detection tuning

[Home](index.md)

Crash detection uses the TMC2130 stallGuard signal, as in stock. 0.9° motors have their own thresholds.
The fork adds G-codes to see how close a move gets to the threshold and to try other settings without
writing the EEPROM:

| G-code | Does |
|---|---|
| `TMC_SG_START_X` … `TMC_SG_STOP` | Prints average and lowest stallGuard reading between the two, and how often the stall output fired |
| `TMC_SET_SGT_X n` | stallGuard threshold until restart; lower is more sensitive, negative allowed |
| `TMC_SET_CUR_X run [hold]` | Motor current until restart |
| `TMC_SET_CRASH 0\|1` | Crash detection off / on until restart, or until a print is recovered or cancelled after a crash, which goes back to the menu setting |

Crash detection is on and off in Settings > Crash det. (normal mode only).

## What was found on the author's printer

- With the threshold at 0 and high currents (X 22, Y 24), free moves up to 200 mm/s never triggered a false
  stall, but hits against an end stop were missed.
- Lower currents make stallGuard more sensitive: at X 12 / Y 16 with threshold -3 all hits at 50 and
  80 mm/s were caught without false alarms; at 120 mm/s most were still missed.
- The author chose X 16 / Y 20, for crash detection. Since a layer shift in Y, `FTS_STEPPER` builds run X at 19 and Y at
  24 by default, for about the torque of stock motors. The thresholds stay at X -5 / Y -3 until they are tested again:
  X 22 with -5 caught hits at 50 and 80 mm/s and missed at 120; Y 24 with -3 missed one at 50 and caught one at 80, so
  expect Y to miss most hits.

Try your own printer with the read-out: run your fastest moves between `TMC_SG_START` and `TMC_SG_STOP`,
lower the threshold until the free moves just stay clear, and check that a deliberate stall is caught.
