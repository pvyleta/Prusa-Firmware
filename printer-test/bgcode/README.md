# On-printer timing of the .bgcode conversion (M1100)

Test firmware: daily build (all languages, FTS_STEPPER + EVENT + HARMONICS + EV_INLINE, HOTEND_FAN_FF, no MMU) plus
BGCODE, built from branch claude/project-thread-2j7n8o on top of PR 218. ACCEL_ADXL345 (M957) is left out only so
that it fits the flash; restore the normal firmware afterwards.

1. Back up and flash bgcode_timing_MULTILANG.hex as usual (mk3s-flash-both-chips notes).
2. python bgcode_timing.py COM5 2 benchy.bgcode
   uploads benchy.bgcode (2.05 MB, PrusaSlicer 2.9 Benchy, PLA) as BENCHY.BGC with the test-only M1101 (base64
   lines, CRC-8 each, about 6-8 min; refuses if BENCHY.BGC exists), checks the card's CRC-32 of the whole file,
   then converts twice. If BENCHY.BGC is already on the card: python bgcode_timing.py COM5 2 - BENCHY.BGC
4. Send back bgcode_timing.log. The lines to read:
   - `bgcode: result 0 BENCHY.GCO, N ms, ...`: the whole conversion
   - `bgcode: ms in A tmpw 0 miss 0 out B`: A = card reads + checksum, B = card writes (includes waiting for
     the card to finish the previous block); the rest of N is unpacking.
   - `stack spare` above ~30 B is fine.
   Simulator (MK404) for comparison: about 31 s, in 4.7 s, out 8.6 s.
4. BENCHY.BGC and the converted BENCHY.GCO (5.4 MB) stay on the card.

The printer stays idle; heaters are off during the conversion and the settings are rebuilt afterwards (the script
checks M503 before and after).
