# Test builds for the first run on the real printer

Both are English MK3S builds (avr-gcc 7.3, Release) for the firmware line that is on the test
printer, commit 358040f16 ("Added the ability to set ChopSync2 PWM SYNC between 0-7"). That commit
is not on branch MK3, so the input shaping work was ported to it by cherry-picking the five
commits of this branch (739b234, c00ba65, 94b1592, 7bac8b3, 826d491) and the start-up notice
option. They applied without conflicts.

| file | what it is |
|---|---|
| `mk3s_358040f_restore.hex` | commit 358040f16 unchanged, to flash back |
| `mk3s_358040f_fts_test11.hex` | 358040f16 plus the port, built with `-DFTS_STEPPER=ON -DFTS_HARMONICS=ON -DSKIP_LIVE_Z_NOTICE=ON` |

Sizes: restore 234,720 B flash and 5,801 B RAM, test build 247,932 B flash and 6,722 B RAM.

In MK404 the test build gives the same net steps as the restore build for `print.gcode` and
`home_between.gcode` (path within 1 step without a shaper, 4 steps with MZV).

Flash with the bootloader over USB:

    avrdude -p atmega2560 -c wiring -P COM5 -b 115200 -D -U flash:w:mk3s_358040f_fts_test11.hex:i

The test build does not show the "first layer calibration" notice at start-up, which otherwise
blocks the serial line until the knob is pressed. It ignores linear advance on print moves and does not handle power panic during a
shaped move. It is for motion tests without filament.

Test build 11 differs from build 8 (sha256 648d582e..., flashed on 2026-12-18) only inside the
`FTS_HARMONICS` code: the sub-step phase is brought back in line after moves on the stock
interrupt, `M594` refuses axes that are not at 8 microsteps, and the correction can be limited
to a speed band (`M594 ... F<mm/s> S<mm/s> H<mm/s>`: fades in between F and S, off again from
H on). On the printer the 2x correction on Y only helps between about 45 and 110 mm/s and makes
slower and faster moves louder, see issue 27.

Build 10 (sha256 949dd753..., flashed on 2026-12-18, no moves made with it yet) was the first
version with the speed band. It decided the gain inside the tick boundary, which took up to
55 us with interrupts off when both axes had a band. Build 11 decides it in the producer and
the boundary only takes it over, for one axis per tick (46 us at most; 43 us without a band,
39 us in a build without the option). Build 11 also limits F, S and H to 255.

On the printer line the crash threshold of X and Y is the single pair `TMC2130_SG_THRS_X/Y`
(0 in these builds); on this branch the 0.9 degree motors have their own pair,
`TMC2130_SG_THRS_X_0_9/Y_0_9`.
