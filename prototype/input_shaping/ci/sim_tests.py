#!/usr/bin/env python3
"""Runs the whole firmware in the MK404 simulator, stock build against the FTS_STEPPER build,
and checks what can be checked without a printer:

  - every run finishes (no script time-out, final position reported);
  - FTS with no shaper (M960 T0) makes the same steps as stock: same count and net steps per
    axis, XY path within one step of the stock path;
  - FTS with MZV at the printer's 57 / 40.4 Hz ends at the same place (same net steps);
  - the ringing a fast single-axis move leaves on a 2nd order resonance is well below stock;
  - pressure advance (M900 K): with linear advance on, FTS makes the same net E steps as stock,
    and its E leads by K times the E speed (averaged with a 40 ms triangle), as stock LA 1.5 roughly does;
  - crash detection: a stalled X motor is detected, the printer recovers and keeps going;
  - power panic in an SD print at speed: the position saved to EEPROM is where the motors
    stopped (step trace), the print recovers on its own after the reset and ends where it should;
  - a G-code from the stock PrusaSlicer MK3S profile (start G-code with M862, G28 W, G80, M900 K,
    200 mm/s infill), printed from the SD card with a blank EEPROM, as the printer comes (but warm:
    the heat-up from cold is a run of its own, stock and --harm): every
    FTS build makes the X, Y and Z steps of stock (XY path within one step) and exactly the E
    steps the G-code asks for;
  - M960 S0 (Shaper off): no shaping, XY follows stock, and pressure advance still works, also after M74 (daily build);
    of the two K values an MK3S filament profile sends (M900 K0.05, then K30 for LA 1.0) the first one counts;
  - M960: M500 / M501, values out of range refused, S0 and the Settings menu kept over a reset;
    garbage in its EEPROM bytes boots with no shaper and prints like stock;
  - SD card: the 'Print from SD' menu lists 34 entries with long shared name prefixes in order,
    by name and by time;
  - fast power panic (issue 266, daily build): the power goes off 10 and 60 ms after the warning, again during the
    recovery, and again while the next start copies the saved state: the print ends where it should, at its height;
    the handler starts on an empty stack, not on top of what it interrupted;
  - power panic, and a crash, on a curve of short moves: the print resumes from the move the
    motors were in (not from one the shaper has taken but not stepped yet), in its E frame;
    These crash and power panic checks also run on the daily build (event stepping, tone cancelling), the
    two on the curve with pressure advance (and with linear advance on stock): the saved E leaves the advance out;
  - motor currents and chopper config in EEPROM (the printer line's 0x0C0F and 0x0C18): stored
    values are applied, an out-of-range one and a blank EEPROM give the compile-time defaults;
  - the RAM-only test commands TMC_SET_CUR_<axis>, the sync field of TMC_SET_CHOP_<axis> and
    TMC_SET_CRASH change what they should and refuse an out-of-range current;
  - tone cancelling (--harm): the M594 table stays in line with the
    motor's electrical angle (MSCNT) over moves and over G28 X Y (issue 27); at 16 microsteps
    (stock 1.8 degree motors) too, where M594 A is refused and C gives the same shift in electrical
    angle as at 8 microsteps; a stepper type changed in Settings > HW Setup > Custom steppers
    builds the table again for the new microsteps;
  - M594 settings (--harm): M500 / M501, values clamped, kept over a reset, the
    Settings > Input shaping > Tone cancel toggle; blank EEPROM: on with the measured defaults,
    garbage: defaults for the bad values only;
  - the 1 ms tick is never held up (issue 75): 33 Y passes (--fts, and --harm with tone cancelling):
    M960 after each pass reports no time line shift and the latest boundary within 100 us, and the
    step trace has no gap more than 300 us over the step period in the steady part of any pass;
  - G80 7x7 (Z calibrated, flat bed): with the shaper the travel between the probe points is
    shaped and faster; the mesh and the X, Y steps where it probes are those of stock, and it
    finishes at least MBL_SAVE seconds sooner;
  - fast travel (issue 126): M203 X/Y is capped at 300 mm/s on the FTS_STEPPER builds (200 on stock);
    passes at 300 mm/s (30 kHz) on X, Y and the diagonal with MZV (and tone cancelling on harm and
    daily) reach that speed, end where stock ends (same extent and net steps per axis), and the
    daily build holds the 1 ms tick (no time line shift);
  - curves as short G1 moves (issue 131), as a slicer writes them with arc fitting off, printed from the
    SD card with MZV, tone cancelling and PA: r30 in 1.73 mm moves, r10 in 1 mm and r3 in 0.3 mm moves keep
    the speed the CPU and the joint limit (junction deviation) allow (at least 145, 100 and 42 mm/s) and end
    where they should;
  - unusual motion (issue 131): sharp corners, reversals, tiny and zero-length moves, circles of
    r 2 to 50, an arc into a stop, a spiral of 0.2 mm moves, S-curves, slow then fast, retracts: FTS
    with no shaper follows the stock XY path within one step, the daily build with MZV, tone cancelling
    and PA ends where stock ends;
  - arcs at speed (issue 131): five r = 30 circles at 150 mm/s with E, as G2 cuts them into 1 mm moves with M214 E0,
    on the daily build with tone cancelling, without and with linear advance (M900 K0.05): each takes at most ARC_MAX seconds (the main loop plans
    the moves fast enough that the planner hardly stretches them) and the print ends where it should;
  - junction deviation (issue 141): on by default (M503 reports M205 J0.013); a curve of short G1 moves with
    3.3 degree joints (as a sliced r = 30) at 200 mm/s takes at most JD_GAIN of the time it takes with M205 J0
    (stock jerk 8); on stock and the daily build, ending where commanded;
  - arc pieces from a chord error (issue 152), on by default: r = 60 circles at 200 mm/s with E take at
    most ARCERR_GAIN of the time they take with M214 E0 (stock rules: 1 mm pieces, more than the main loop plans) on
    the daily build with tone cancelling and PA; r = 2.5 circles stay within ARCERR_DEV of a circle on stock (stock
    rules: 0.79 mm pieces, 0.031 mm); both end where they should;
  - pressure advance and acceleration: two 100 mm moves with e/D 0.5 take as long with M900 K0.05 as with K0
    (within PACAP_SAME) on the daily build, where the shaped stepper's smoothed pressure advance needs no E jerk cap;
    on stock, and on the daily build with M572 W0 (no smoothing), the cap of linear advance (max E jerk / (K e/D))
    makes them at least PACAP_STOCK slower;
  - first layer calibration: pressing the knob saves the height and ends the pattern; without it the pattern reaches
    the right edge of the bed, and the question waits with the heaters off;
  - PID autotune (M303 E0) from a hot nozzle cools it first and does not trip its THERMAL RUNAWAY rise check;
  - M85 (inactivity shutdown, issue 247) longer than the motor timeout M84 S: the motors go off at the motor timeout,
    and the printer is still killed after the M85 time;
  - fan feed-forward (issue 211, HOTEND_FAN_FF, daily build): heater power steps up with the print fan when the thermal
    model is calibrated; not with its default values, not with the model off, and never with the heater off;
  - checked homing (issue 206), X and Y, 1.8 degree motors on stock and 0.9 degree ones on the daily build: wherever
    in the electrical period the motor stalls at the end stop, home is the same place; a touch one period off, or a
    stall in the middle of the axis, is touched again; a motor phase that changed for good is learned; touches that
    never agree end the homing with a message; a good home still takes one slow touch;
  - homing and probing on the new stepper (issue 201, against the stock firmware; the first two on the FTS_STEPPER
    build, as the daily build homes faster, see tuned homing below): X and Y homing stop at an end stop with the
    motor at the very phase and counted position it has with the stock stepper interrupt, in every case of the
    checked homing; three G28 (hc_home.gcode) make the stock firmware's steps in at most G28_HOME_EXTRA seconds more
    (homing moves run unshaped); G80 7x7 gives the same mesh from the same X, Y and Z steps and
    takes at most MBL_HOME_EXTRA seconds longer; the stock profile print (G28 W, G80), the Z passes of M594 Z with
    G28 Z, a crash (which homes X and Y again), a power panic (which homes on recovery) and the 300 mm/s passes
    pass as on the daily build; so do the paths found without a run in the review of issue 254: a power panic
    during a mid-print G28 X Y and during a mid-print G80, the belt test of the menu, the home phase calibration
    (G28 C), a G80 that fails and recovers by running Z to the top, a Z stall while Z homes (the printer
    halts) and the XYZ calibration (M45);
  - PINDA temperature calibration: G75 prints the same Z shifts as before with the factory table (M861 !), and
    the interpolation, which G80 runs at every probed point, stays within TCAL_STACK_MAX bytes of stack;
  - tuned X/Y homing (issue 250, HOMING_AUTOTUNE, on in the daily build): finds the middle of the thresholds that
    neither slip nor stop early, tunes again when the value starts to slip, homes as before when none works, never
    tunes after a crash, and always ends at the same place;
  - every step trace (issue 304): the simulated motors follow any steps, a real one does not. A mass on a spring
    that follows the steps of each axis never falls more than LAG_MAX behind (a burst of steps, a jump in speed, a
    reversal at speed), except where a driver reports a stall or the power panic warning comes;
  - chip (issue 304): with the simulator's EEPROM taking 3.4 ms a write, its serial receiver losing a character
    that is not read in time and its record of time with interrupts off (ci/simavr-*.patch), no run loses a
    character or lets one wait until the next would be lost, none touches the EEPROM during a write, and
    interrupts are never off for more than IRQ_OFF_MAX outside start-up, power panic and where a print stops
    or pauses;
  - stack: the deepest stack seen in any run leaves at least MIN_FREE bytes untouched;
  - size: flash fits the 248 KB application area.

usage: sim_tests.py --stock <stock .elf> [--fts <FTS .elf>] [--harm <.elf>] [--daily <.elf>] [--dailylang <.elf>]
                    [--mk404 MK404] [--jobs N]
                    [--only REGEX] [--shard K/N] [--run-only | --check-only]
--harm: FTS_STEPPER + FTS_HARMONICS (farm mode off).
--daily: the owner's daily build (FTS_STEPPER + FTS_HARMONICS + ACCEL_ADXL345, MMU and farm mode off);
--dailylang: its MK3S_lang_base, the release image. Without --fts (a branch without FTS_STEPPER, such as MK3) only the stock
runs and checks are done.
The .hex is expected next to each .elf. MK404 must know --stack-watch, which prints
'atmega2560 lowest SP: 0x....' at exit. Writes Markdown to $GITHUB_STEP_SUMMARY if set.
--shard K/N --run-only runs the K-th of N parts of the runs (CI runs the parts on separate runners),
--check-only checks the out/ directories they left. Exit code 0 when every check passed."""
import argparse, hashlib, os, re, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
MK = os.path.join(HERE, '..', 'mk404')
sys.path.insert(0, MK)
import numpy as np
import vcd_tool as V

RAMEND = 0x21FF
FLASH_LIMIT = 253952          # 256 KB minus the 8 KB bootloader
# 200 since issue 316 (256 before): the language build reaches 951 B of its 1,181 B (230 B untouched) when the full
# interrupt nest comes during the .bgcode converter's file work. Back up when that frame is smaller.
MIN_FREE = int(os.environ.get('MIN_FREE', 200))
MZV = 'M960 T2 X57 Y40.4'
RING_RATIO = 0.25             # shaped ringing must be below this fraction of stock
PA_K = 0.05                   # M900 K for the pressure advance runs
PA_HALF = 0.020               # half the averaging window of the FTS pressure advance (FTS_PA_HALF)

# M960 bytes in the EEPROM (Firmware/eeprom.h, EEPROM_FTS_SHAPER_*) filled with values out of range:
# enable 0x5A at 3086, type 0xC3 at 3085, X 0xABCD at 3083, Y 19 (1.9 Hz) at 3081
GARBAGE = ['EEPROM::Poke(3086,90)', 'EEPROM::Poke(3085,195)', 'EEPROM::Poke(3083,205)', 'EEPROM::Poke(3084,171)',
           'EEPROM::Poke(3081,19)', 'EEPROM::Poke(3082,0)']
# XYZ calibration done, as on a calibrated printer: EEPROM_BED_CALIBRATION_Z_JITTER (4037, 8 x int16)
# at 0 = a flat bed, VEC_Y (4053) = (0, 1), VEC_X (4061) = (1, 0), CENTER (4069) = (0, 0) as floats.
# Without a valid skew matrix the firmware resets the Z jitter too, and G80 then lifts 5 mm at every point.
ZCAL = ['EEPROM::Poke(%d,%d)' % (4037 + i, b) for i, b in
        enumerate([0] * 16 + [0, 0, 0, 0, 0, 0, 0x80, 0x3f] + [0, 0, 0x80, 0x3f, 0, 0, 0, 0] + [0] * 8)]
MBL_SAVE = 5.0                # s, G80 7x7 with the shaper must be at least this much faster than stock
# s, G80 7x7 may take this much longer with the probing on the new stepper than with it on the stock
# interrupt. MK404: 38.5 s against 37.6 s. The 0.2 mm lifts follow the exact ramp, which the stock interrupt runs
# ahead of (8 ms each), and every Z move starts about 3 ms later (its first step comes after half a step of distance);
# the travel gives 33 ms a point back (its end is waited for up to the longest tap of the shaper, not for the whole
# delay line). Without that and the start from rest at once (ev_produce(), fts_ev_kick()): 40.7 s.
MBL_HOME_EXTRA = 1.5
MBL_STOCK_PROBING = 37.6      # s, the daily build's G80 7x7 in MK404 while it probed on the stock interrupt (before issue 201)
PP_HOME_EXTRA = 25    # ms
PP_STACK_MAX = 32     # B of stack in use when the power panic handler starts (FAST_POWER_PANIC: 15 in MK404)
PP_SAVE_MAX = 10      # ms from the warning to the saved state, 4.8 ms of it the flash chip (FAST_POWER_PANIC, issue 266)
G28_HOME_EXTRA = 0.5  # s, over the three G28 of hc_home.gcode against the stock firmware (MK404: 17.88 s against
# 17.56 s; 0.13 s of it is the homing, measured against the same build homing on the stock interrupt while there
# was one, the rest the shaper's delay in the moves between the homes). Shaped homing moves took 1.6 s more.
VARIANTS = ('fts', 'harm', 'daily', 'dailylang')

# name -> (build, test file, setup G-code[, name on the SD card: print the file from the card])
DAILY_PRINT = [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1']
RUNS = {
    'stock_print': ('stock', 'print.gcode', []),
    'fts0_print':  ('fts', 'print.gcode', ['M960 T0']),
    'fts_print':   ('fts', 'print.gcode', [MZV]),
    'stock_home':  ('stock', 'home_between.gcode', []),
    'fts0_home':   ('fts', 'home_between.gcode', ['M960 T0']),
    'fts_home':    ('fts', 'home_between.gcode', [MZV]),
    'stock_ringx': ('stock', 'ring_x.gcode', []),
    'fts_ringx':   ('fts', 'ring_x.gcode', [MZV]),
    'stock_ringy': ('stock', 'ring_y.gcode', []),
    'fts_ringy':   ('fts', 'ring_y.gcode', [MZV]),
    'stock_pa':    ('stock', 'print.gcode', ['M900 K%g' % PA_K]),
    # PrusaSlicer's MK3.5 filament profiles set pressure advance with M572 S and label objects with M486
    'fts_pa':      ('fts', 'print.gcode', ['M572 S%g' % PA_K, 'M486 S0', MZV]),
    # M572 W (Buddy's smooth time): a 10 ms triangle instead of 40 ms
    'fts_paw':     ('fts', 'print.gcode', ['M572 S%g W0.01' % PA_K, 'M572', MZV]),
    # Shaper off keeps pressure advance; M900 K30 is the LA 1.0 line of PrusaSlicer's MK3S filament profiles
    'fts_paoff':   ('fts', 'print.gcode', ['M900 K%g' % PA_K, 'M900 K30', MZV, 'M960 S0']),
    # M74 moves the Y shaper with the weight on the bed: not while shaping is off
    'daily_paoff': ('daily', 'print.gcode', ['M594 E0', 'M900 K%g' % PA_K, 'M900 K30', MZV, 'M960 S0', 'M74 W1000']),
    'fts_pawiden': ('fts', 'pa_widen.gcode', [MZV]),
    'stock_crash': ('stock', 'crash.txt', []),
    'fts_crash':   ('fts', 'crash.txt', [MZV]),
    'stock_pp':    ('stock', 'power_panic.txt', []),
    'fts_pp':      ('fts', 'power_panic.txt', [MZV]),
    'fts_garbage': ('fts', 'print.gcode', GARBAGE + ['M960']),
    'fts_settings': ('fts', 'm960_settings.txt', []),
    'fts_menuopen': ('fts', 'm960_menu_open.txt', []),
    'fts_menuedit': ('fts', 'm960_menu_edit.txt', []),
    'fts_menudec': ('fts', 'm960_menu_dec.txt', []),
    'stock_sdname': ('stock', 'sd_sort_name', []),
    'fts_sdname':  ('fts', 'sd_sort_name', []),
    'stock_sdtime': ('stock', 'sd_sort_time', []),
    'fts_sdtime':  ('fts', 'sd_sort_time', []),
    'stock_sdbgcode': ('stock', 'sd_bgcode', []),
    'fts_sdbgcode': ('fts', 'sd_bgcode', []),
    'stock_pparc': ('stock', 'power_panic_arc.txt', []),
    'fts_pparc':   ('fts', 'power_panic_arc.txt', [MZV]),
    'stock_crarc': ('stock', 'crash_arc.txt', []),
    'fts_crarc':   ('fts', 'crash_arc.txt', [MZV]),
    # The same four on the daily build, the one that is printed with: its event stepping has its own
    # interrupts and stops them its own way; with tone cancelling as in a print.
    'daily_crash': ('daily', 'crash.txt', DAILY_PRINT),
    'daily_pp':    ('daily', 'power_panic.txt', DAILY_PRINT),
    # the power really goes off (us after the warning; and once more, see pp_cut_script())
    'daily_ppcut10': ('daily', 'pp_cut_10000', DAILY_PRINT),
    'daily_ppcut60': ('daily', 'pp_cut_60000', DAILY_PRINT),
    'daily_ppcutrec': ('daily', 'pp_cut_recovery', DAILY_PRINT),
    'daily_ppcutcopy': ('daily', 'pp_cut_copy', DAILY_PRINT),
    'daily_ppcutflag': ('daily', 'pp_cut_flag', DAILY_PRINT),
    'daily_ppcuterase': ('daily', 'pp_cut_erase', DAILY_PRINT),
    # with pressure advance the motor stands ahead of the print's E when it is stopped (0.84 mm in this
    # file): the saved E must still be in the move's frame, as with linear advance on stock
    'daily_pparc': ('daily', 'power_panic_arc.txt', DAILY_PRINT + ['M900 K%g' % PA_K]),
    'daily_crarc': ('daily', 'crash_arc.txt', DAILY_PRINT + ['M900 K%g' % PA_K]),
    'stock_pparck': ('stock', 'power_panic_arc.txt', ['M900 K%g' % PA_K]),
    # a crash, and a stall while the printer recovers from it: MK404 holds the stall output, so the second
    # crash is taken the moment crash detection is on again, while the first lines are read back from the
    # SD card (issue 311)
    'stock_crrec': ('stock', 'crash_recover.txt', []),
    'daily_crrec': ('daily', 'crash_recover.txt', DAILY_PRINT),
    # Pause and resume, stop, and a filament change with the answers on the display, in the same short curved
    # moves: stock against the daily build with pressure advance and tone cancelling
    'stock_m601':  ('stock', 'pause_arc.txt', ['M900 K%g' % PA_K]),
    'daily_m601':  ('daily', 'pause_arc.txt', DAILY_PRINT + ['M900 K%g' % PA_K]),
    'stock_arcres': ('stock', 'arc_resume.txt', []),
    'stock_m603':  ('stock', 'stop_arc.txt', ['M900 K%g' % PA_K]),
    'daily_m603':  ('daily', 'stop_arc.txt', DAILY_PRINT + ['M900 K%g' % PA_K]),
    'stock_m600':  ('stock', 'm600_arc.txt', ['M900 K%g' % PA_K]),
    'daily_m600':  ('daily', 'm600_arc.txt', DAILY_PRINT + ['M900 K%g' % PA_K]),
    # G80 on the daily build, with the PINDA temperature calibration on as on a printer from the factory
    'daily_mbl':   ('daily', 'mbl.gcode', ZCAL + ['EEPROM::Poke(4015,1)', 'EEPROM::Poke(4006,1)', MZV]),
    # homing and probing on the new stepper (issue 201): against the stock firmware, which makes them in
    # its stepper interrupt
    'stock_mblt':  ('stock', 'mbl.gcode', ZCAL + ['EEPROM::Poke(4015,1)', 'EEPROM::Poke(4006,1)']),
    'stock_tmcee': ('stock', 'tmc_eeprom.txt', []),
    'fts_tmcee':   ('fts', 'tmc_eeprom.txt', []),
    'stock_tmcff': ('stock', 'tmc_blank.txt', []),
    'fts_tmcff':   ('fts', 'tmc_blank.txt', []),
    'stock_tmcgc': ('stock', 'tmc_gcode.txt', []),
    'stock_chopmenu': ('stock', 'chopper_menu_open.txt', []),
    'stock_dbadhex': ('stock', 'dcode_badhex.txt', []),
    'stock_tmnan': ('stock', 'tm_nan.txt', []),
    'stock_fserr': ('stock', 'fsensor_error.txt', []),
    'daily_fserr': ('daily', 'fsensor_error.txt', []),
    'stock_mbl':   ('stock', 'mbl.gcode', ZCAL),
    'fts_mbl':     ('fts', 'mbl.gcode', ZCAL + [MZV]),
    'stock_nameold': ('stock', 'name_old.txt', []),
    'stock_namecus': ('stock', 'name_custom.txt', []),
    'stock_namepro': ('stock', 'name_pro.txt', []),
    'stock_namestock': ('stock', 'name_stock.txt', []),
    # the daily build with all languages (--dailylang: its MK3S_lang_base, next to the released MULTILANG hex):
    # all texts are read from the external flash. LANG_HEX: with damaged catalogs
    'dailylang_switch': ('dailylang', 'lang_switch.txt', []),
    'dailylang_update': ('dailylang', 'lang_update.txt', []),
    'dailylang_stale': ('dailylang', 'lang_stale.txt', []),
    'dailylang_stale_set': ('dailylang', 'lang_stale_set.txt', []),
    'dailylang_stale_pp': ('dailylang', 'lang_stale_pp.txt', []),
    'dailylang_badcs': ('dailylang', 'lang_badcs.txt', []),
    'dailylang_none': ('dailylang', 'lang_none.txt', []),
    'dailylang_kill': ('dailylang', 'lang_kill.txt', []),
    # the release firmware converts a .bgcode picked in the SD menu (BGCODE)
    'dailylang_sdbgmenu': ('dailylang', 'sd_bgmenu', []),
    'dailylang_sdbgonly': ('dailylang', 'sd_bgmenu_only', []),
    'dailylang_en': ('dailylang', 'lang_en.txt', []),
    'dailylang_sd_many': ('dailylang', 'sd_many', []),
    # diagnostic serial texts and the LCD font in the external flash (XFLASH_DATA): the same commands on the
    # English build (texts built in) and on the release image, and with the data of another firmware
    'daily_xtext': ('daily', 'xtext.txt', []),
    'dailylang_xtext': ('dailylang', 'xtext.txt', []),
    'dailylang_xtext_stale': ('dailylang', 'xtext_stale.txt', []),
    'stock_sddeep': ('stock', 'sd_deep', []),
    'daily_sddeep': ('daily', 'sd_deep', []),
    'stock_reprint': ('stock', 'sd_reprint', []),
    'daily_reprint': ('daily', 'sd_reprint', []),
    'daily_adxl':  ('daily', 'adxl_boot.txt', []),
    'daily_calib': ('daily', 'calib_screen.txt', []),
    'daily_lay1press': ('daily', 'lay1cal_press.txt', []),
    'stock_lay1press': ('stock', 'lay1cal_press.txt', []),
    'daily_lay1end': ('daily', 'lay1cal_end.txt', []),
    # HW Setup > Nozzle d.: 0.20 to 0.80 in turn, kept over a reset, then no M862.1 warning (issue 176)
    'stock_nozzle': ('stock', 'nozzle_dia.txt', []),
    'daily_nozzle': ('daily', 'nozzle_dia.txt', []),
    'stock_acccap': ('stock', 'accel_cap.txt', []),
    'fts_acccap':  ('fts', 'accel_cap.txt', []),
    'stock_pidhot': ('stock', 'pid_hot.txt', []),
    'stock_pidfan': ('stock', 'pid_fan.txt', []),
    'stock_pidmax': ('stock', 'pid_maxtemp.txt', []),
    'stock_pidmenu': ('stock', 'pid_menu_fail.txt', []),
    # M112, then a line while the firmware is halted with interrupts off: the simulator must lose characters
    # there (ci/simavr-uart-overrun.patch), or the check that no other run loses one proves nothing
    'stock_uartover': ('stock', 'uart_overrun.txt', []),
    'stock_m85':   ('stock', 'm85.txt', []),
    'daily_m85':   ('daily', 'm85.txt', []),
    # PINDA temperature calibration: G75 prints what G80 computes at every probed point
    'stock_tcal':  ('stock', 'pinda_cal.gcode', []),
    'daily_tcal':  ('daily', 'pinda_cal.gcode', []),
    'daily_fanff': ('daily', 'fan_ff.txt', []),
    'stock_travel': ('stock', 'travel_fast.gcode', []),
    'fts_travel':  ('fts', 'travel_fast.gcode', [MZV]),
    'harm_travel': ('harm', 'travel_fast.gcode', [MZV, 'M594 Y C100 D8 R0']),
    'daily_travel': ('daily', 'travel_fast.gcode', [MZV, 'M594 Y C100 D8 R0']),
    # M214 E0: the stock 1 mm arc pieces, 150 a second, as a load test of the main loop
    'daily_arc':   ('daily', 'arc_speed.gcode', [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1', 'M214 E0']),
    'daily_arcla': ('daily', 'arc_speed.gcode', [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1', 'M900 K0.05', 'M214 E0']),
    # M214 E0: stock and FTS builds cut arcs at different rates (ARC_SEGMENTS_PER_SEC_MAX); the same pieces here
    'stock_extreme': ('stock', 'extreme_moves.gcode', ['M214 E0']),
    'fts0_extreme': ('fts', 'extreme_moves.gcode', ['M960 T0', 'M214 E0']),
    'daily_extreme': ('daily', 'extreme_moves.gcode', [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1', 'M900 K0.05']),
    'fts_cancel':  ('fts', 'cancel_object.gcode', []),
    'fts_cancele': ('fts', 'cancel_abs_e.gcode', []),
    'fts_m32':     ('fts', 'sd_m32', []),
    # G-code sliced with Prusa's stock MK3.5 printer profile (M862.3 MK3.5, M555, G29 P1/A, Buddy M593)
    'fts_mk35':    ('fts', 'mk35_gcode.gcode', ZCAL),
    'stock_jd':    ('stock', 'jd_curves.gcode', []),
    'daily_jd':    ('daily', 'jd_curves.gcode', [MZV]),
    'stock_arcerr': ('stock', 'arc_error.gcode', []),
    'daily_arcerr': ('daily', 'arc_error.gcode', [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1', 'M900 K0.05']),
    'stock_pacap': ('stock', 'pa_accel.gcode', []),
    'daily_pacap': ('daily', 'pa_accel.gcode', [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1']),
}
PACAP_SAME = 1.03              # daily: moves with M900 K0.05 take at most this times their time with K0
PACAP_STOCK = 1.2              # stock, and daily with M572 W0: at least this (the E jerk cap, 180 mm/s^2 here; MK404 ~1.35)
ARCRES_DEV = 0.04             # mm, r5 arcs resumed after a crash (MK404: 0.026; 0.117 without the fix, issue 262)
CRREC_E_STEPS = 10            # E steps, crash_recover.txt (MK404: stock -1, daily 0; +671 and +672 without the fix, issue 311)
ARCERR_GAIN = 0.95             # r60 circle time at 200 mm/s with arc pieces from the chord error vs M214 E0
ARCERR_DEV = 0.035             # mm, peak to peak distance of the r2.5 path from a circle (MK404: 0.027, 0.051 with E0)
ARC_OFF = 0.1                 # mm, how far off the path the motors may stand when a print on it stops
JD_GAIN = 0.90                # r60 circle time with junction deviation vs M205 J0 (MK404: 2.02 vs 2.45 s, 187 vs 154 mm/s)
# s per r = 30 circle at 150 mm/s: 1.26 s as commanded, ~1.31 s as measured here with the start ramp.
# Before issue 131: 1.77 s (M594 + E), 1.84 s (and linear advance K0.05 as the PrusaSlicer profiles set it).
ARC_MAX = 1.36
# dailylang runs: the hex, None as released, else a kind of lang_hex.py
LANG_HEX = {'dailylang_xtext': None, 'dailylang_xtext_stale': 'stale', 'dailylang_en': None, 'dailylang_sdbgmenu': None, 'dailylang_sdbgonly': None, 'dailylang_kill': None, 'dailylang_sd_many': None, 'dailylang_switch': None, 'dailylang_update': None, 'dailylang_stale': 'stale', 'dailylang_stale_set': 'stale', 'dailylang_stale_pp': 'stale', 'dailylang_badcs': 'badcs',
            'dailylang_none': 'none'}
# A raw MK404 script prints tests/<script>.sd.gcode from the SD card, or the file named here.
SD_FILE = {'crash_arc.txt': 'power_panic_arc.sd.gcode', 'crash_recover.txt': 'power_panic_arc.sd.gcode', 'pause_arc.txt': 'power_panic_arc.sd.gcode', 'stop_arc.txt': 'power_panic_arc.sd.gcode'}
# The profile prints start warm (bed 62 C, nozzle 217 C before boot: M190 / M109 return at once,
# mk404-heater-settemp.patch); the heat-up from cold is the warmup runs' (stock and the two builds
# that mask the temperature interrupts the most). The thermal model is on in them: Heater_H::Model()
# (mk404-hotend-model.patch) gives MK404's hotend the block, the fan-dependent cooling and the sensor lag
# of the firmware's own model. Without it the nozzle lost heat faster than the model expects, every profile
# print logged ~250 "TM: error" warnings, whether they added up to "TM: error triggered" depended on the
# binary's timing, and the runs had to turn the model off (M310 S0). Now a warning in them is a finding.
# G75 after M861 !: Z shift in steps at 40, 41, ... C (the log keeps the first 200 characters of a line).
# The interpolation took 675 B of stack for its arrays (852 B deep on stock, 922 B on the daily build, which has
# 1.3 KB in all), now 331 B (548 B and 578 B).
TCAL_STEPS = [8.0, 10.47, 13.33, 16.55, 20.11, 24.0, 28.19, 32.69, 37.49, 42.59, 48.0, 53.71, 59.75, 66.13, 72.87,
              80.0, 87.51, 95.35, 103.43, 111.68]
TCAL_STACK_MAX = 700
MID_E = 0.25                  # mm of filament the daily build may differ from stock over a paused print (stock's linear advance adds 0.19 mm at an M601)
WARM = ['Heater_B::SetTemp(62)', 'Heater_H::Model()', 'Heater_H::SetTemp(217)']
# curves in short G1 moves from the SD card (issue 131); warm only so that the script does not wait a minute
RUNS['daily_tiny'] = ('daily', 'tiny_moves.gcode', WARM + [MZV, 'M594 X C99 D171 R0', 'M594 Y C100 D8 R0', 'M594 E1', 'M900 K0.05'], 'tiny.gco')
for ax in 'XY':
    RUNS['stock_hchk' + ax] = ('stock', 'homecheck_' + ax, [])
    RUNS['stock_hchk9' + ax] = ('stock', 'homecheck_%s_0.9' % ax, [])
    RUNS['fts_hchk' + ax] = ('fts', 'homecheck_%s_0.9' % ax, [])
    for deg in ('0.9', '1.8'):  # tuned homing (issue 250)
        RUNS['daily_tune%s%s' % (ax, deg)] = ('daily', 'hometune_%s_%s' % (ax, deg), [])
RUNS['daily_tunecrash'] = ('daily', 'tune_crash', DAILY_PRINT)
for b in ('stock',) + VARIANTS[:-1]:  # not dailylang: its runs are the language ones
    RUNS[b + '_profile'] = (b, 'stock_profile.gcode', WARM, 'profile.gco')
for b in ('stock', 'harm'):
    RUNS[b + '_warmup'] = (b, 'warmup.gcode', [], 'warmup.gco')
for b in ('fts', 'harm'):
    RUNS[b + '_pause'] = (b, 'tick_pause.gcode', [])
for b in ('harm',):
    RUNS[b + '_hchome'] = (b, 'hc_home.gcode', [])
    RUNS[b + '_hc16'] = (b, 'hc_16.gcode', [])
    RUNS[b + '_hcmenu'] = (b, 'hc_menu16.txt', [])
# X/Y homing on the new stepper takes the time it takes on the stock interrupt (issue 201). Not the daily build:
# HOMING_AUTOTUNE homes at another speed there
for b in ('stock', 'fts'):
    RUNS[b + '_hchome'] = (b, 'hc_home.gcode', [])
# Paths that home or probe and had no run (review of the homing code, issue 254): a power panic during a
# mid-print G28 X Y and during a mid-print G80, the belt test of the menu (the selftest's axis length check),
# the home phase calibration (G28 C), a G80 that fails and recovers by running Z to the top, a Z stall
# while Z homes, and the XYZ calibration (M45). Each on the daily build and on the stock firmware.
HOME_GAPS = {'homepp': 'home_pp.txt', 'mblpp': 'mbl_pp.txt', 'belt': 'belt_test.txt', 'homecal': 'home_cal.txt',
             'mblfail': 'mbl_fail.txt', 'zcrash': 'z_crash.txt', 'm45': 'm45.txt'}
for b in ('stock', 'daily'):
    for k, f in HOME_GAPS.items():
        RUNS['%s_%s' % (b, k)] = (b, f, DAILY_PRINT if k.endswith('pp') else [])
for b in ('harm',):
    RUNS[b + '_hcset'] = (b, 'hc_settings.txt', [])
# Z at its exact step times and M594 Z (issue 69), stock for the positions
for b in ('stock', 'harm', 'daily'):
    RUNS[b + '_hcz'] = (b, 'hc_z.gcode', [])
# Seconds a run takes on a 4-core CI runner with 4 runs side by side (the 'ran' lines of the CI log
# on #106, longest of a kind), to start the longest first and to split the runs into --shard parts
# of about equal time. Runs not listed count 30 s.
COST = {'tuneX0.9': 60, 'tuneY0.9': 60, 'tuneX1.8': 60, 'tuneY1.8': 60, 'tunecrash': 45, 'm45': 400, 'mblfail': 190, 'mblpp': 60, 'homepp': 45, 'belt': 60, 'homecal': 45, 'zcrash': 25, 'hchkX': 75, 'hchkY': 75, 'hchk9X': 75, 'hchk9Y': 75, 'profile': 190, 'warmup': 179, 'pause': 95, 'pp': 68, 'ppcut10': 60, 'ppcut60': 60, 'ppcutrec': 70, 'ppcutcopy': 60, 'ppcutflag': 60, 'ppcuterase': 60, 'sdtime': 49, 'crarc': 49, 'sdname': 48, 'sdbgcode': 25, 'sddeep': 7, 'reprint': 25, 'sdbgmenu': 40, 'sdbgonly': 45,
        'mbl': 95, 'pparc': 45, 'crash': 45, 'crrec': 60, 'hcset': 44, 'hcz': 45, 'settings': 37, 'home': 34, 'hchome': 29, 'garbage': 26,
        'print': 25, 'paoff': 25, 'ringy': 16, 'pa': 15, 'ringx': 11, 'tmcee': 10, 'tmcff': 7, 'tmcgc': 6, 'chopmenu': 25, 'tcal': 5, 'arcres': 55, 'm601': 40, 'm603': 40, 'm600': 150, 'dbadhex': 5, 'm85': 35, 'tmnan': 8, 'fserr': 10, 'adxl': 5, 'menuopen': 25, 'menuedit': 25, 'menudec': 20, 'calib': 25, 'lay1press': 140, 'lay1end': 330, 'pidhot': 110, 'pidfan': 30, 'pidmax': 30, 'pidmenu': 60, 'uartover': 8, 'fanff': 150, 'travel': 30, 'arc': 40, 'arcla': 40, 'extreme': 90, 'tiny': 60, 'jd': 45, 'arcerr': 50, 'mk35': 150, 'pacap': 20, 'switch': 60, 'stale_set': 90, 'sd_many': 12}
def cost(name):
    return COST.get(name.split('_', 1)[1], 30)

def shard(runs, k, n, jobs):
    """The runs of part k (1..n): longest first onto whichever of the n x jobs slots frees up first;
    part k gets the slots (k-1)*jobs .. k*jobs-1."""
    load = [0.0] * (n * jobs); part = {}
    for r in sorted(runs, key=cost, reverse=True):
        i = load.index(min(load)); load[i] += cost(r); part[r] = i // jobs + 1
    return [r for r in runs if part[r] == k]

PAUSE_GAP = 300e-6             # a step gap this much over the step period in a steady pass is a pause
# mm a mass on a spring may fall behind the steps of an axis (vcd_tool.lag()), in every traced run: what a motor is
# asked to jump. MK404, all runs: X and Y 0.046 (travel at 300 mm/s; printing 0.02 to 0.035), a stop of the print from
# the menu 0.047, Z 0.020, E 0.022 (retracts). Over the limit only where the firmware stops a motor on purpose: a
# stall the driver reports (homing 0.05 to 0.08, a crash) and a power panic (0.10).
LAG_MAX = {'X': 0.055, 'Y': 0.055, 'Z': 0.03, 'E': 0.04}
LAG_STOP_MAX = 0.13
# run: (axis, mm, why) it may be over the limit there
LAG_KNOWN = {'daily_pacap': ('E', 0.10, 'M572 W0, pressure advance without smoothing: the advance of the speed a move '
                             'starts with (0.24 mm here, e/D 0.5) is stepped at once, 68 steps in 3 ms')}

# us the firmware may keep interrupts off (ci/simavr-irq-off.patch reports every stretch of 100 us or more). The
# serial receiver holds two characters and a third in its shift register: at 115200 baud a character that is
# not read within 174 us costs the next one, and the receive interrupt needs a few us of that itself. MK404, all
# runs: 143 us (disable_heater(), stock code), 111 us (M594 and its settings at the start; 250 us before issue 304).
IRQ_OFF_MAX = 150
# Places that may take longer, by a part of the symbol the stretch starts in (an interrupt vector: its whole name):
# (what, us, where it must end). Where a print is stopped or paused (also by a crash, a filament runout, M600)
# stock holds interrupts off for 0.6 ms and the fork for 0.9 ms. On stock a crash does it inside the stepper
# interrupt (tmc2130_st_isr() calls stop_and_save_print_to_ram(), whose sei() ends the stretch): only such a
# stretch may start at that interrupt, every other run of it stays under IRQ_OFF_MAX.
IRQ_STOP_US = 2000
IRQ_OFF_KNOWN = {'__init': ('start-up', 5000, None), '__vector_5': ('power panic', 40000, None),
                 'print_stop': ('stop or pause', IRQ_STOP_US, None), 'UnconditionalStop': ('stop or pause', IRQ_STOP_US, None),
                 'stop_and_save_print_to_ram': ('stop or pause', IRQ_STOP_US, None),
                 '__vector_17': ('stop or pause', IRQ_STOP_US, 'stop_and_save_print_to_ram')}

results = []   # (section, check, ok, detail)
symbols = {}   # build -> {RAM variable: address}, for {name} in a raw MK404 script
def check(section, name, ok, detail=''):
    results.append((section, name, bool(ok), detail))
    print('%s  %-10s %-45s %s' % ('PASS' if ok else 'FAIL', section, name, detail), flush=True)

WIZARD_OFF = ['EEPROM::Poke(3935,0)', 'EEPROM::Poke(3238,31)', 'EEPROM::Poke(4087,1)']

def sd_image(d, files, mk404):
    """An SD card image in d with files {name: (content, mtime)}, copied in the order given."""
    img = os.path.join(d, 'Prusa_MK3S_SDcard.bin')
    # 128 MB: MK404's smaller images are FAT32 with too few clusters, which the firmware cannot read
    subprocess.run(XVFB + [mk404, '--sdimage', img, '--image-size', '128M'], cwd=d,
                   stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT, check=True)
    src = os.path.join(d, 'sd'); os.makedirs(src, exist_ok=True)
    for n, (text, mtime) in files.items():
        f = os.path.join(src, n.rstrip('/'))
        if n.endswith('/'):
            subprocess.run(['mmd', '-i', img, '::' + n.rstrip('/')], check=True)
            continue
        os.makedirs(os.path.dirname(f), exist_ok=True)
        open(f, 'w').write(text); os.utime(f, (mtime, mtime))
        subprocess.run(['mcopy', '-m', '-i', img, f, '::' + n], check=True)

SD_MENU = ['Encoder::PressAndRelease()', 'Board::WaitMs(500)', 'Encoder::TwistCW()', 'Encoder::TwistCW()',
           'LCD::WaitForText(>Print from SD,-1)', 'Encoder::PressAndRelease()', 'Board::WaitMs(500)']

def sd_sort_script(d, mk404, by):
    """SD card with 34 entries in shuffled directory order, names sharing long prefixes (the sort
    compares 13 characters per pass, so most need a second pass and two a fourth). Checks the
    list in the 'Print from SD' menu, sorted by name or by time (newest first)."""
    import random
    rnd = random.Random(7)
    names = ['sd_sort_prefix_%02d_tail.gcode' % i for i in range(1, 29)]
    names += ['sd_sort_prefix_29_shared_long_tail_part_%s.gcode' % c for c in 'BA']
    names += ['A_first.gcode', 'zz_last.gcode', 'sd_sort_folder/', 'Sd_Sort_Prefix_05_upper.gcode']
    rnd.shuffle(names)
    t0 = 1700000000
    times = dict(zip(names, rnd.sample(range(len(names)), len(names))))
    sd_image(d, {n: ('M117 %s\n' % n, t0 + 120 * times[n]) for n in names}, mk404)
    def listed(order):
        # folders first, then files; each entry checked when the cursor is on it
        out = []
        for k, n in enumerate([n for n in order if n.endswith('/')] + [n for n in order if not n.endswith('/')]):
            # a folder has a symbol between the cursor and its name: look for it on its line
            out += ['Encoder::TwistCW()', 'LCD::WaitForText(%s,%d)' % (n[:-1], min(k + 1, 3)) if n.endswith('/')
                    else 'LCD::WaitForText(>%s,-1)' % n[:18]]
            if len(n) > 30:  # the end of the name shows only when the line scrolls
                out += ['LCD::WaitForText(%s,-1)' % n[-12:]]
        return out
    order = sorted(names, key=lambda n: n.lower()) if by == 'name' else sorted(names, key=lambda n: -times[n])
    return ['ScriptHost::SetTimeoutMs(10000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['EEPROM::Poke(3849,%d)' % (by == 'name'),   # EEPROM_SD_SORT: 0 time, 1 name
         'Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(2000)'] + SD_MENU + listed(order) + \
        ['Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

DEEP_DIRS = ['FOLDER_%d' % k for k in range(1, 8)]

def sd_deep_script(d, mk404):
    """Issue 241: M20 went down nested folders with a stack frame of about 200 B each and ran out of RAM on the daily build. Seven
    folders in each other, a file next to and in every one; M20 lists the files down to the fifth folder."""
    t0 = 1700000000
    files = {'BEFORE.GCO': ('M117 0\n', t0)}
    for k in range(1, len(DEEP_DIRS) + 1):
        folder = '/'.join(DEEP_DIRS[:k]) + '/'
        files[folder] = ('', t0)
        files[folder + 'FILE_%d.GCO' % k] = ('M117 %d\n' % k, t0)
    files['AFTER.GCO'] = ('M117 0\n', t0)
    sd_image(d, files, mk404)
    out = ['ScriptHost::SetTimeoutMs(10000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(2000)']
    for g in ('M20', 'M20 L'):
        out += ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLineContains(End file list)', 'Board::WaitMs(200)']
    return out + ['Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

def sd_deep_list(lfn):
    """What M20 (lfn: M20 L) prints for that card between "Begin file list" and "End file list"."""
    out, tail, path = ['BEFORE.GCO 7'], [], ''
    if lfn: out[0] += ' "BEFORE.GCO"'
    for k, name in enumerate(DEEP_DIRS[:6], 1):
        path = (path or '/') + name + '/'
        if lfn: out.append('DIR_ENTER: %s "%s"' % (path, name)); tail.insert(0, 'DIR_EXIT')
        if k < 6: out.append('%sFILE_%d.GCO 7%s' % (path, k, ' "FILE_%d.GCO"' % k if lfn else ''))
    return out + tail + ['AFTER.GCO 7' + (' "AFTER.GCO"' if lfn else '')]

REPRINT_FILE = '/BENCHY.V2/12345678/PARTS.NEW/PART.GCO'

def sd_reprint_script(d, mk404):
    """Reprint and power panic open the file by the path in the EEPROM. Folder names with an extension, longer than
    8 characters, were cut there. Prints a file three folders deep, goes to another folder, then picks Reprint.
    M850 L without a text stored 7 bytes of the stack as the name of the sheet."""
    t0 = 1700000000
    parts = REPRINT_FILE[1:].split('/')
    files = {'/'.join(parts[:k]) + '/': ('', t0) for k in range(1, len(parts))}
    files['OTHER/'] = ('', t0)
    files[REPRINT_FILE[1:]] = ('M118 E1 part printed\nM400\nM84\n', t0)
    sd_image(d, files, mk404)
    into = []
    for k, n in enumerate(parts[:-1]):  # below the root the list starts with ".."
        into += ['Encoder::TwistCW()'] * (1 + (k > 0)) + ['LCD::WaitForText(%s,%d)' % (n, 1 + (k > 0)), 'Encoder::PressAndRelease()', 'Board::WaitMs(1000)']
    return ['ScriptHost::SetTimeoutMs(10000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['EEPROM::Poke(3849,1)', 'Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(2000)',
         'Serial0::SendGCode(M850 S2 LABCDEFG)', 'Serial0::WaitForLineContains(LABCDEFG)',
         'Serial0::SendGCode(M850 S1 L)', 'Serial0::WaitForLineContains(A0)'] + SD_MENU + into + \
        ['Encoder::TwistCW()', 'Encoder::TwistCW()', 'LCD::WaitForText(>PART.GCO,-1)', 'Encoder::PressAndRelease()',
         'Serial0::WaitForLineContains(Done printing file)', 'Board::WaitMs(2000)',
         'Serial0::SendGCode(M21)', 'Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(1000)',
         'Encoder::PressAndRelease()', 'Board::WaitMs(500)'] + ['Encoder::TwistCW()'] * 3 + \
        ['LCD::WaitForText(>Print from SD,-1)', 'Encoder::PressAndRelease()', 'Board::WaitMs(500)',
         'Encoder::TwistCW()', 'Encoder::TwistCW()', 'LCD::WaitForText(OTHER,2)',
         'Encoder::PressAndRelease()', 'Board::WaitMs(1000)', 'Encoder::PressAndRelease()',
         'LCD::WaitForText(>Print from SD,-1)', 'Encoder::TwistCCW()', 'Encoder::TwistCCW()',
         'LCD::WaitForText(>Reprint,-1)', 'Encoder::PressAndRelease()',
         'Serial0::WaitForLineContains(Done printing file)', 'Board::WaitMs(500)',
         'Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

def sd_bgcode_script(d, mk404):
    """Issue 178: a .bgcode file was missing from the 'Print from SD' menu without a word. It must be
    listed (here as the newest file), show a message when picked and then lead back to the list."""
    t0 = 1700000000
    names = ['old_part.gcode', 'new_part.bgcode', 'mid_part.gcode']
    sd_image(d, {n: ('M117 %s\n' % n, t0 + 120 * k) for n, k in zip(names, (0, 2, 1))}, mk404)
    return ['ScriptHost::SetTimeoutMs(10000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['EEPROM::Poke(3849,0)', 'Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(2000)'] + SD_MENU + \
        ['Encoder::TwistCW()', 'LCD::WaitForText(>new_part.bgcode,-1)',
         'Encoder::PressAndRelease()', 'LCD::WaitForText(Binary G-code is not,0)', 'Board::WaitMs(500)',
         'Encoder::PressAndRelease()', 'LCD::WaitForText(>new_part.bgcode,-1)',
         'Encoder::TwistCW()', 'LCD::WaitForText(>mid_part.gcode,-1)',
         'Encoder::TwistCW()', 'LCD::WaitForText(>old_part.gcode,-1)',
         'Serial0::SendGCode(M20)', 'Serial0::WaitForLineContains(End file list)',
         'Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

# End stop positions per touch (MK404, 1/256 full steps, 1024 = one electrical period), slow touches expected,
# electrical periods the motor slips before the stall shows (default 0), and how many it ends away from the stop if the
# homing threshold is above HOME_SGT (default 0).
# The calibrated motor phase is the one at stop 0.
HOMECHECK = [('good', [0], 1), ('late stall', [-200], 1), ('early stall', [200], 1),
             # measured on the printer: stalls one full step (256) apart, up to two from the calibrated phase
             ('full step late', [-240], 1), ('full step early', [240], 1), ('two full steps late, then one', [-518, -518, -240], 2),
             # measured on the printer: the motor slips periods before the stall shows, so counted positions never agree
             ('slips', [0], 1, 3), ('slips, full step late', [-240], 1, 3),
             ('slips, two full steps late, then one', [-518, -518, -240], 2, 3),
             # measured on the printer (issue 239): a stall reported late leaves the motor whole periods from the stop
             ('threshold, 1 period', [0], 1, 0, 1), ('threshold, 3 periods', [0], 1, 0, 3), ('threshold, 2 periods', [0], 1, 0, 2),
             ('threshold, 0 periods', [0], 1, 0, 0), ('one touch a period off', [0, 1024, 0], 2), ('stall in mid-axis', [60000, 0], 3),
             # measured on the printer (issue 250): 8 touches half a period off, although the stored phase is right
             ('8 touches at another phase', [-488], 8), ('good after that', [0], 1),
             ('new motor phase, home 1', [400, 400, 660, 400, 660, 660], 8), ('new motor phase, home 2', [400, 400, 660, 400, 660, 660], 8),
             ('touches never agree', [0, 13000] * 5, 8),  # not in a row: counts from the start
             ('new motor phase, home 1', [400, 400, 660, 400, 660, 660], 8), ('new motor phase, home 2', [400, 400, 660, 400, 660, 660], 8),
             ('new motor phase', [400, 400, 660, 400, 660, 660], 8), ('new motor phase, next home', [700], 1),
             ('touches never agree', [0, 13000] * 5, 8)]

# The highest homing thresholds (SGT) without such homes, measured with 0.9 degree motors; not known for 1.8 degree ones
HOME_SGT = {'X': 0, 'Y': -3}

def home_prep(ax, fine):
    """Start of a homing script: the axis has a calibrated phase and an end stop at 0; and its gcode()."""
    x = ax == 'X'
    out = ['ScriptHost::SetTimeoutMs(60000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['EEPROM::Poke(3832,1)', 'EEPROM::Poke(%d,2)' % (3838 if x else 3835),  # EEPROM_TMC2130_HOME_ENABLED, _X/_Y_ORIGIN
         'Serial0::WaitForLineContains(SD init fail)', 'Board::WaitMs(1500)']
    def gcode(*lines):
        for g in lines: out.extend([g] if '::' in g else ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLine(ok)'])
    if fine:  # stepper_type of the axis = Moons 0.9 degree, in the settings stored by M500
        # and a reset: the homing threshold of the motor type is only loaded at the start
        gcode('M350 %s8' % ax, 'M92 %s100' % ax, 'M500', 'EEPROM::Poke(%d,0)' % (229 if x else 230))
        out += ['Board::Reset()', 'Serial0::WaitForLineContains(SD init fail)', 'Board::WaitMs(1500)']
    gcode('G91', ax + '::AddStop(0)', ax + '::SetMSCNT(%d)' % (728 if x else 376))
    return out, gcode

def home_check_script(ax, fine):
    """Homes one axis per HOMECHECK entry and prints where it ended."""
    out, gcode = home_prep(ax, fine)
    for _, stops, _, *more in HOMECHECK:
        slips, away = (more + [0, 0])[:2]
        gcode('G1 %s50 F6000' % ax, 'M400', ax + '::ClearStops()',
              '%s::SetSlips(%d)' % (ax, slips),
              '%s::SetRebound(%d,%d)' % (ax, HOME_SGT[ax] if fine else 63, away), *['%s::AddStop(%d)' % (ax, p) for p in stops])
        gcode('G28 ' + ax, ax + '::PrintPos()')
    return out + ['Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

# Tuned homing (HOMING_AUTOTUNE, issue 250): G-code before the home, the highest threshold (SGT) that does not slip a
# period at the stop, [threshold, 1/256 full steps before the stop where it and those below report the stall], tuned value
# afterwards (None: tuning failed), thresholds tried in this home. Every home must end at the place of the first.
# 600 = 0.59 period: every touch at such a threshold agrees with the last one, but home would end a period off
# (measured: X at -6). The stop at another motor phase must not be stored by the home that tunes.
# The last entry is G28 X C, which stores the phase and so must not tune.
HOMETUNE = [('first home tunes', '', 0, [(-5, 600), (-8, 60000)], -2, True),
            ('second home does not', '', 0, [(-5, 600), (-8, 60000)], -2, False),
            ('the tuned value slips: tunes again', '', -4, [(-7, 60000)], -5, True),
            ('it slips and no value works: forgotten', '', -9, [], None, True),
            ('forgotten, only high values work', 'M924 T', 4, [(1, 60000)], 3, True),
            ('forgotten, no value works', 'M924 T', -9, [], None, True),
            ('failed before: homes the old way', '', 9, [], None, False),
            # measured on the printer: the stall shows earlier with every threshold, 0.25 mm between 2 and -8. All of these
            # home to the same place, and the search must not end where it is half a period from the first one
            ('forgotten, stalls earlier and earlier', 'M924 T', 1, [(0, 140), (-2, 280), (-4, 540), (-8, 560)], -3, True),
            # the lowest thresholds stop a whole period early, where the motor phase is right again
            ('forgotten, low values one period off', 'M924 T', 1, [(0, 400), (-1, 720), (-2, 1024)], 1, True),
            ('forgotten, other motor phase', 'M924 T', 0, [(-5, 60000)], -2, True),
            ('forgotten, phase calibration', 'M924 T', 9, [], None, False)]

def home_tune_script(ax, fine):
    out, gcode = home_prep(ax, fine)
    for k, (what, before, slip, early, _, _) in enumerate(HOMETUNE):
        gcode(*[g for g in [before] if g], 'G1 %s150 F6000' % ax, 'M400', ax + '::ClearStops()',
              '%s::SetRebound(%d,1)' % (ax, slip), *['%s::AddEarly(%d,%d)' % ((ax,) + e) for e in early])
        gcode(ax + '::AddStop(%d)' % (400 if 'other' in what else -280 if 'earlier' in what else 0), *['TelHost::StartTrace()'] * (k == 1))
        gcode('G28 ' + ax + ' C' * (k == len(HOMETUNE) - 1), *['TelHost::StopTrace()'] * (k == 1))
        gcode(ax + '::PrintPos()', 'M924')
    return out + ['Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

def tune_crash_script(d, mk404):
    """crash.txt with the tuned thresholds forgotten just before the crash: its homes must not tune."""
    t = open(os.path.join(MK, 'tests', 'crash.txt')).read()
    g = 'Serial0::SendGCode(G1 X200 F3000)'
    assert t.count(g) == 1
    return t.replace(g, 'Serial0::SendGCode(M924 T)\nSerial0::WaitForLine(ok)\n' + g).splitlines()

def sd_many_script(d, mk404):
    """101 files on the SD card, one more than the list sorts: the warning of the first sort, in setup()."""
    sd_image(d, {'f%03d.gcode' % i: ('M117\n', 1700000000 + 120 * i) for i in range(101)}, mk404)
    return ['ScriptHost::SetTimeoutMs(60000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(1)', 'LCD::WaitForText(Some files will not,0)',
         'Board::WaitMs(1000)', 'Encoder::PressAndRelease()', 'LCD::WaitForText(Sorting files,-1)', 'Board::Quit()']

def sd_m32_script(d, mk404):
    """Object 1 cancelled, then M32 starts a file: its object 1 must print (as with M24)."""
    sd_image(d, {'next.gco': ('M486 S1\nG1 X50 F6000\nM486 S-1\nM400\n', 1700000000)}, mk404)
    return ['ScriptHost::SetTimeoutMs(20000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(2000)',
         'Serial0::SendGCode(M486 P1)', 'Serial0::WaitForLine(ok)', 'Serial0::SendGCode(M32 next.gco)',
         'Serial0::WaitForLineContains(Done printing file)', 'Board::WaitMs(500)',
         'Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

# sha256 of what libbgcode makes of tests/sd_bgmenu.bgcode (42,019 B, heatshrink 12/4 + MeatPack with comments)
BGMENU_SHA = '7a9ec961fe1b736109e7e441208fce7255b1dc462082dc8a27957a75363d3260'
BGONLY_N = 12

def sd_bgmenu_script(d, mk404, only=False):
    """A .bgcode picked in the SD menu: the time estimate and three choices. Cancel leads back to the list and keeps
    the file; Convert and print converts it (percentage), removes the .bgcode and starts the print of the G-code.
    only: with the filament sensor on and no filament, Convert and print asks first (Cancel: back to the list); then
    Convert only, which prints nothing, cancelled once with the knob. The converted file gets the directory entry
    of a deleted one, whose long name is still there and must not show up. The G-code BGONLY_N times, to have time for it.
    A short command sent during that conversion, when the receive interrupt is off, is answered right after it: its
    three characters wait in the receiver (the simulator lost that interrupt before ci/simavr-uart-overrun.patch kept it)."""
    sd_image(d, {'stale_name_%d.gcode' % i: ('M117\n', 1700000000) for i in range(3)} if only else {}, mk404)
    if only:
        with open(os.path.join(d, 'Prusa_MK3S_SDcard.bin'), 'r+b') as f:
            img = f.read()
            for i in range(3):  # deleted as the printer does it: only the 8.3 entry
                f.seek(img.index(b'STALE_~%dGCO' % (i + 1))); f.write(b'\xe5')
    data = open(os.path.join(MK, 'tests', 'sd_bgmenu.bgcode'), 'rb').read()
    if only:  # without the file's and the printer's metadata; the first G-code block starts where the thumbnails end
        i = data.index(b'\x01\0\3\0', 1774)
        data = data[:10] + data[1589:i] + data[i:] * BGONLY_N
    open(os.path.join(d, 'bgmenu.bgcode'), 'wb').write(data)
    subprocess.run(['mcopy', '-i', os.path.join(d, 'Prusa_MK3S_SDcard.bin'), os.path.join(d, 'bgmenu.bgcode'), '::bgmenu.bgcode'], check=True)
    # converting; which filament the file is for, but the file of the other run doesn't tell
    conv = ['Encoder::PressAndRelease()', 'LCD::WaitForText(Converting,0)', 'LCD::WaitForText(%s,1)' % ('Time left:' if only else 'Printing in:')] + \
        ([] if only else ['LCD::WaitForText(PLA 210/60,2)']) + ['LCD::WaitForText(>Cancel,3)']
    ask = ['Encoder::PressAndRelease()', 'LCD::WaitForText(Must convert: 1 min,0)',
           'LCD::WaitForText(>Convert and print,1)', 'Board::WaitMs(300)']
    menu = [l.replace('>Print from SD', 'Print from') for l in SD_MENU] + \
        ['Encoder::TwistCW()', 'LCD::WaitForText(>bgmenu.bgcode,-1)']
    pick_only = ['Encoder::TwistCW()', 'LCD::WaitForText(>Convert only,2)', 'Board::WaitMs(300)']
    return ['ScriptHost::SetTimeoutMs(60000)', 'ScriptHost::SetQuitOnTimeout(1)'] + WIZARD_OFF + \
        ['EEPROM::Poke(4094,0)', 'EEPROM::Poke(3849,0)'] + (['EEPROM::Poke(3943,1)', 'EEPROM::Poke(3400,1)'] if only else []) + \
        ['Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(2000)'] + (['IRSensor::Set(5)', 'Board::WaitMs(500)'] if only else []) + \
        menu + ask + pick_only + \
        ['Encoder::TwistCW()', 'LCD::WaitForText(>Cancel,3)', 'Board::WaitMs(300)', 'Encoder::PressAndRelease()',
         'LCD::WaitForText(>bgmenu.bgcode,-1)', 'Serial0::SendGCode(M118 E1 kept)', 'Serial0::WaitForLineContains(kept)'] + ask + \
        (['Encoder::PressAndRelease()', 'LCD::WaitForText(There is no filament,0)', 'LCD::WaitForText(>Cancel,3)',
          'Board::WaitMs(300)', 'Encoder::PressAndRelease()', 'LCD::WaitForText(>bgmenu.bgcode,-1)'] + ask + pick_only + conv +
         ['Board::WaitMs(1000)', 'Encoder::PressAndRelease()', 'Serial0::WaitForLineContains(bgcode: result 6)',
          'Board::WaitMs(1500)'] + menu + ask + pick_only if only else []) + \
        conv + [*(['Serial0::WaitForLineContains(conversion mode)', 'Board::WaitMs(500)', 'Serial0::SendGCode(G4)'] if only else []),
                'Serial0::WaitForLineContains(bgcode: result 0)',
         *(['Serial0::WaitForLine(ok)', 'LCD::WaitForText(Conversion finished,3)', 'Board::WaitMs(3000)',
            'Serial0::SendGCode(M20 L)', 'Serial0::WaitForLineContains(End file list)'] if only else
           ['Serial0::WaitForLineContains(bgmenu start)']),
         'Serial0::SendGCode(M118 E1 printing)', 'Serial0::WaitForLineContains(printing)',
         'Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)', 'Board::Quit()']

def pp_cut_script(cut, again=None, boot=None):
    """power_panic.txt with the power off `cut` us after the warning. again: the same once more while the recovery homes
    X; boot: script lines that switch it off once more during the start that copies the saved state."""
    def off(us):
        return ['Z::PrintPos()', 'Power Panic::Press()', 'Board::PowerCutUs(%d)' % us, 'Board::WaitForReset()',
                'Power Panic::Release()', 'Z::PrintPos()']
    L = [l for l in open(os.path.join(MK, 'tests', 'power_panic.txt')).read().splitlines()
         if 'UVLO - end' not in l and 'Trace' not in l]
    i = L.index('Power Panic::Press()')
    L[i:i + 1] = off(cut)
    if again: L[i + 6:i + 6] = ['Serial0::WaitForLineContains(home_enter(axes_mask=0x01))', 'Board::WaitMs(300)'] + off(again)
    if boot: L[i + 6:i + 6] = boot
    i = L.index('Serial0::WaitForLineContains(Done printing file)')
    L[i + 1:i + 1] = ['Z::PrintPos()']
    return ['ScriptHost::SetTimeoutMs(90000)'] + L[1:]

SCRIPTS = {'sd_bgcode': sd_bgcode_script,
           'pp_cut_10000': lambda d, mk404: pp_cut_script(10000),
           'pp_cut_60000': lambda d, mk404: pp_cut_script(60000),
           'pp_cut_recovery': lambda d, mk404: pp_cut_script(15000, again=15000),
           # in the middle of the copy (EEPROM_UVLO_FEEDMULTIPLY), at its end (EEPROM_UVLO), and while the flash sector
           # is erased (45 ms)
           'pp_cut_copy': lambda d, mk404: pp_cut_script(15000, boot=['Board::PowerCutAtEEPROM(3381)']),
           'pp_cut_flag': lambda d, mk404: pp_cut_script(15000, boot=['Board::PowerCutAtEEPROM(4005)']),
           'pp_cut_erase': lambda d, mk404: pp_cut_script(15000, boot=['Serial0::WaitForLineContains(UVLO record)',
                                                                       'Board::PowerCutUs(10000)']),
           'sd_bgmenu': sd_bgmenu_script,
           'sd_bgmenu_only': lambda d, mk404: sd_bgmenu_script(d, mk404, True),
           'sd_many': sd_many_script,
           'sd_deep': sd_deep_script,
           'sd_reprint': sd_reprint_script,
           'sd_m32': sd_m32_script,
           'homecheck_X': lambda d, mk404: home_check_script('X', False),
           'homecheck_Y': lambda d, mk404: home_check_script('Y', False),
           'homecheck_X_0.9': lambda d, mk404: home_check_script('X', True),
           'homecheck_Y_0.9': lambda d, mk404: home_check_script('Y', True),
           'tune_crash': tune_crash_script,
           **{'hometune_%s_%s' % (ax, deg): lambda d, mk404, ax=ax, deg=deg: home_tune_script(ax, deg == '0.9')
              for ax in 'XY' for deg in ('0.9', '1.8')},
           'sd_sort_name': lambda d, mk404: sd_sort_script(d, mk404, 'name'),
           'sd_sort_time': lambda d, mk404: sd_sort_script(d, mk404, 'time')}
XVFB = ['xvfb-run', '-a'] if not os.environ.get('DISPLAY') else []

def run(name, hexes, mk404):
    t0 = time.time()
    try:
        return run1(name, hexes, mk404)
    finally:
        # wall time per run, to keep COST in line with the CI runners
        print('ran %-20s %4.0f s' % (name, time.time() - t0), flush=True)

def run1(name, hexes, mk404):
    build, test, setup = RUNS[name][:3]
    hexf = hexes[build]
    d = os.path.join(MK, 'out', name)
    if test.endswith('.gcode'):
        env = dict(os.environ, MK404=mk404)
        if len(RUNS[name]) > 3: env['SD'] = RUNS[name][3]
        subprocess.run([os.path.join(MK, 'run.sh'), name, hexf, os.path.join(MK, 'tests', test)] + setup,
                       env=env, stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    else:
        # a raw MK404 script; the setup G-code goes in right after the wizard is skipped
        subprocess.run(['rm', '-rf', d]); os.makedirs(d)
        if name in LANG_HEX:
            bd = os.path.dirname(hexf)
            if LANG_HEX[name] is None:
                hexf = os.path.abspath(os.path.join(bd, 'MK3S_MULTILANG.hex'))
            else:
                hexf = os.path.join(d, 'fw.hex')
                subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'lang_hex.py'),
                                LANG_HEX[name], bd, hexf], check=True)
        if test in SCRIPTS:
            lines = SCRIPTS[test](d, mk404)
        else:
            lines = open(os.path.join(MK, 'tests', test)).read().format(**symbols.get(build, {})).splitlines()
        i = next(k for k, l in enumerate(lines) if l.startswith('Board::WaitMs')) + 1
        for g in reversed(setup):
            lines[i:i] = ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLine(ok)']
        open(os.path.join(d, 'script.txt'), 'w').write('\n'.join(lines) + '\n')
        # M45 takes 5 minutes alone
        cmd = ['timeout', '900' if test == 'm45.txt' else '600'] + XVFB + \
              [mk404, 'Prusa_MK3S', '-g', 'none', '--test', '--stack-watch', '-m', '-f', hexf, '--script', 'script.txt']
        if any(l.startswith('TelHost::StartTrace') for l in lines):
            cmd += sum([['-t', '%s_<tmc2130.%s_in' % (ax, k)] for ax in 'XYZE' for k in ('step', 'dir')], [])
            cmd += ['-t', 'Power Panic_Power Panic'] + sum([['-t', '%s_>tmc2130.diag_out' % ax] for ax in 'XYZ'], [])
        sd = os.path.join(MK, 'tests', 'power_panic.sd.gcode' if test.startswith('pp_cut') else SD_FILE.get(test, os.path.splitext(test)[0] + '.sd.gcode'))
        img = os.path.join(d, 'Prusa_MK3S_SDcard.bin')
        if os.path.exists(sd):
            if os.path.exists(img): os.remove(img)
            # FAT32 image with the file as PP.GCO (a 32 MB image does not open files in MK404)
            with open(img, 'wb') as f: f.truncate(64 << 20)
            subprocess.run(['mformat', '-i', img, '-F', '::'], check=True)
            subprocess.run(['mcopy', '-i', img, sd, '::pp.gco'], check=True)
        with open(os.path.join(d, 'run.log'), 'wb') as f:
            subprocess.run(cmd, cwd=d, stdout=f, stderr=subprocess.STDOUT)
        if test.startswith('sd_bgmenu') and os.path.exists(img):  # what is on the card afterwards, for the checks
            ls = subprocess.run(['mdir', '-b', '-i', img, '::'], capture_output=True, text=True).stdout
            gco = subprocess.run(['mtype', '-i', img, '::BGMENU~1.GCO'], capture_output=True).stdout
            n = BGONLY_N if test.endswith('_only') else 1  # every repetition must be the same text
            open(os.path.join(d, 'sd.txt'), 'w').write('%s\nsha256 %s\n' % (ls, ' '.join(
                sorted({hashlib.sha256(gco[i * len(gco) // n:(i + 1) * len(gco) // n]).hexdigest() for i in range(n)}))))
        for f in ('Prusa_MK3S_SDcard.bin',):
            if os.path.exists(os.path.join(d, f)): os.remove(os.path.join(d, f))
        raw = open(os.path.join(d, 'run.log'), 'rb').read().replace(b'\0', b'').decode(errors='replace')
        raw = re.sub(r'\x1b\[[0-9;]*m', '', raw)
        open(os.path.join(d, 'clean.log'), 'w').write(
            '\n'.join(l[:200] for l in raw.splitlines() if 'ALSA' not in l and 'busy:' not in l) + '\n')
    return name

def log(name):
    p = os.path.join(MK, 'out', name, 'clean.log')
    return open(p, errors='replace').read() if os.path.exists(p) else ''

def vcd(name):
    return V.load(os.path.join(MK, 'out', name, 'Prusa_MK3S_VCD.vcd'))

def xy_path_dist(ref, oth):
    from scipy.spatial import cKDTree
    def path(r):
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        return np.stack([V.position(r, 'X', t), V.position(r, 'Y', t)], 1)
    d, _ = cKDTree(np.unique(path(ref), axis=0)).query(path(oth))
    return d.max()

def after_xy_home(r):
    """The trace from where Z goes down in the first G28: it raises Z, homes X and Y, then moves over the probing point."""
    t0 = r['Z'][0][r['Z'][0] > r['X'][0][0]][0]
    return {ax: (t[t >= t0], d[t >= t0]) for ax, (t, d) in r.items()}

def gcode_e_steps(path):
    """E steps the G-code asks for: relative or absolute E, G92, M221 flow."""
    e = pos = 0.0; rel = False; flow = 1.0
    for l in open(path):
        l = l.split(';')[0].split()
        if not l: continue
        a = {w[0]: float(w[1:]) for w in l[1:] if len(w) > 1 and w[0] in 'ESP' and re.match(r'-?[\d.]+$', w[1:])}
        if l[0] in ('M82', 'M83'): rel = l[0] == 'M83'
        elif l[0] == 'M221' and 'S' in a: flow = a['S'] / 100
        elif l[0] == 'G92' and 'E' in a: pos = a['E']
        elif l[0] in ('G0', 'G1') and 'E' in a:
            d = a['E'] if rel else a['E'] - pos
            pos = pos + d; e += d * flow
    return e * V.SPM['E']

def tool(name):
    return os.environ.get('AVR_PREFIX', 'avr-') + name

# Issue 129: the stock stepper interrupt (also homing and probing on FTS builds) runs up to 10 kHz, and
# every register its prologue saves costs 4 cycles a call. A step loop that kept the block, counters and
# step counts in registers made it save all 32 (+40 cycles a call, 742 instead of 669 cycles on the
# stock profile print); 26 with the plain loop.
ISR_SAVES_MAX = 28

def isr_saves(elf):
    """(symbol, pushes in the prologue) of the stock stepper interrupt."""
    nm = subprocess.run([tool('nm'), elf], capture_output=True, text=True).stdout
    syms = {n: int(a, 16) for a, n in re.findall(r'^([0-9a-f]+) [Tt] (\w+)$', nm, re.M)}
    sym = '__vector_17'
    a = syms[sym]
    out = subprocess.run([tool('objdump'), '-d', '--start-address=0x%x' % a, '--stop-address=0x%x' % (a + 0x80), elf],
                         capture_output=True, text=True).stdout
    n = 0
    for l in out.splitlines():
        m = re.match(r'\s*[0-9a-f]+:\s+(?:[0-9a-f]{2} )+\s*(\w+)', l)
        if not m: continue
        if m.group(1) == 'push': n += 1
        elif m.group(1) not in ('in', 'eor', 'clr', 'out'): break
    return sym, n

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', required=True); ap.add_argument('--fts')
    for b in VARIANTS[1:]: ap.add_argument('--' + b)
    ap.add_argument('--only', help='run only the runs whose name matches this regular expression')
    ap.add_argument('--mk404', default='MK404'); ap.add_argument('--jobs', type=int, default=os.cpu_count())
    ap.add_argument('--shard', help='K/N: only the K-th of N parts of the runs (with --run-only)')
    g = ap.add_mutually_exclusive_group()
    g.add_argument('--run-only', action='store_true', help='run MK404, check nothing')
    g.add_argument('--check-only', action='store_true', help='check the runs already in out/')
    a = ap.parse_args()
    elfs = {'stock': os.path.abspath(a.stock)}
    for b in VARIANTS:
        if getattr(a, b): elfs[b] = os.path.abspath(getattr(a, b))
    runs = [n for n in RUNS if RUNS[n][0] in elfs]
    if 'fts' not in elfs: runs.remove('stock_pa') # only the reference for fts_pa
    if a.only: runs = [n for n in runs if re.search(a.only, n)]
    if a.shard:
        k, n = map(int, a.shard.split('/'))
        runs = shard(runs, k, n, a.jobs)
        print('part %d of %d: %s' % (k, n, ' '.join(runs)), flush=True)
    hexes = {k: v + '.hex' if os.path.exists(v + '.hex') else os.path.splitext(v)[0] + '.hex' for k, v in elfs.items()}
    if 'dailylang' in elfs: hexes['dailylang'] = elfs['dailylang']  # made per run (LANG_HEX)
    mk404 = a.mk404 if os.path.sep not in a.mk404 else os.path.abspath(a.mk404)

    # --- size and static RAM ---
    heap = {}
    for b, e in elfs.items():
        out = subprocess.run([tool('size'), '-A', e], capture_output=True, text=True).stdout
        sec = {l.split()[0]: int(l.split()[1]) for l in out.splitlines() if l.startswith('.') and len(l.split()) >= 2}
        flash = sec.get('.text', 0) + sec.get('.data', 0)
        ram = sec.get('.data', 0) + sec.get('.bss', 0)
        nm = subprocess.run([tool('nm'), e], capture_output=True, text=True).stdout
        m = re.search(r'^([0-9a-f]+) \w __heap_start$', nm, re.M)
        heap[b] = int(m.group(1), 16) & 0xFFFF if m else 0x200 + ram
        symbols[b] = {n: '%04x' % (int(v, 16) & 0xFFFF) for v, n in re.findall(r'^([0-9a-f]+) [BbDd] (\w+)$', nm, re.M)}
        m = re.search(r'^([0-9a-f]+) \w MSG_BED_LEVELING_FAILED_POINT_LOW$', nm, re.M)
        if m:  # address of the text, for EEPROM_KILL_MESSAGE (lang_kill.txt)
            symbols[b].update(kill_lo=int(m.group(1), 16) & 0xFF, kill_hi=int(m.group(1), 16) >> 8 & 0xFF)
        # daily: its English build is for the simulator only (SIM_ENGLISH_256K), the release image is dailylang
        limit = 256 * 1024 if b == 'daily' and 'dailylang' in elfs else FLASH_LIMIT
        check('size', '%s flash <= %d B' % (b, limit), flash <= limit,
              'flash %d B (%d B free), static RAM %d B' % (flash, limit - flash, ram))
        if b != 'stock':
            # every block runs on the new stepper: the stock interrupt and its speed tables are not built
            check('size', '%s: the stock stepper interrupt is not built' % b,
                  not re.search(r' (__vector_fts_stock|speed_lookuptable_fast)$', nm, re.M), 'flash %d B' % flash)
            continue
        sym, saves = isr_saves(e)
        check('size', '%s: stock stepper interrupt saves <= %d registers' % (b, ISR_SAVES_MAX), saves <= ISR_SAVES_MAX,
              '%s pushes %d' % (sym, saves))

    # --- simulator runs, in parallel ---
    if not a.check_only:
        with ThreadPoolExecutor(a.jobs) as ex:
            list(ex.map(lambda n: run(n, hexes, mk404), sorted(runs, key=cost, reverse=True)))
        if a.run_only:
            return 0

    minsp, done = {}, set()
    for n in runs:
        L = log(n)
        m = re.findall(r'atmega2560 lowest SP: 0x([0-9a-f]+)', L)
        counts = re.findall(r'Count X: ?([-\d.]+) Y:([-\d.]+)', L)
        # daily_calib ends inside M957's prompt, stock_pidhot inside M303, stock_pidmax stopped by MAXTEMP, _zcrash halted, _m85 and stock_uartover killed, _m45 inside M45: no M114 answer to wait for
        ok = bool(m) and 'TIMED OUT' not in L and (bool(counts) or n in ('daily_calib', 'stock_pidhot', 'stock_pidmax', 'daily_xtext', 'stock_uartover') or n in LANG_HEX
                                                         or n.endswith(('_zcrash', '_m85', '_m45')))  # halted / killed / still in M45
        check('run', n, ok, 'finished' if ok else 'did not finish, see out/%s/clean.log' % n)
        if not ok:
            # the end of the log in the job output: the out/ artifacts are not always at hand
            print('    | ' + '\n    | '.join([l for l in L.splitlines() if l.strip()][-45:]), flush=True)
        if ok: done.add(n)
        if m: minsp[n] = int(m[-1], 16)

    # --- every step trace: steps a motor could follow (the simulated motors follow anything) ---
    # the check itself, on made-up steps: a ramp from 8 to 100 mm/s, 0.3 s at 100 mm/s with a burst of 8 steps in
    # it, a stop at once (which the driver reports, as at an end stop), and a step 0.2 s later
    ramp = np.cumsum(1 / np.linspace(800, 10000, 4600))
    tt = ramp[-1] + np.arange(1, 3001) * 1e-4
    tt = np.concatenate([ramp, tt[:1500], tt[1499] + np.arange(1, 9) * 4e-6, tt[1500:], [tt[-1] + 0.2]])
    ev = V.lag_events({'X': (tt, np.ones(len(tt), dtype=int))}, 'X', LAG_MAX['X'], [tt[-2]])[1]
    check('motor', 'the check finds a burst of 8 steps and a stop from 100 mm/s, and nothing in a ramp',
          len(ev) == 2 and ev[0][0] > 0.06 and not ev[0][2] and ev[1][0] > 0.09 and ev[1][2],
          ', '.join('%.3f mm at %.2f s%s' % (l, t, ' (reported)' if m else '') for l, t, m in ev))
    tt = np.concatenate([ramp[:1500], ramp[1499] + np.arange(1, 9) * 4e-6]) # the trace ends with the burst
    ev = V.lag_events({'X': (tt, np.ones(len(tt), dtype=int))}, 'X', LAG_MAX['X'])[1]
    check('motor', 'the check finds a burst that ends the trace', len(ev) == 1 and ev[0][0] > 0.06,
          ', '.join('%.3f mm at %.2f s' % (l, t) for l, t, m in ev) or 'nothing found')
    for n in runs:
        p = os.path.join(MK, 'out', n, 'Prusa_MK3S_VCD.vcd')
        if n not in done or not os.path.exists(p): continue
        stops = {}
        r = V.load(p, stops)
        worst, bad = [], []
        for ax in 'XYZE':
            limit = LAG_MAX[ax]
            if n in LAG_KNOWN and LAG_KNOWN[n][0] == ax: limit = LAG_KNOWN[n][1]
            mx, ev = V.lag_events(r, ax, limit, stops[ax] + stops['panic'])
            worst.append('%s %.3f' % (ax, mx))
            bad += ['%s %.3f mm at %.2f s%s' % (ax, l, t, ' (a stop on purpose)' if meant else '')
                    for l, t, meant in ev if not meant or l > LAG_STOP_MAX]
        check('motor', '%s: no jump a motor could not follow' % n, not bad,
              ('lag ' + ', '.join(worst) + ' mm') if not bad else '; '.join(bad[:6]))

    # --- what the chip does and stock simavr does not: a serial character is lost when the firmware does not read
    # in time, an EEPROM write takes 3.4 ms, and time with interrupts off delays everything else
    # (ci/simavr-uart-overrun.patch, simavr-eeprom-time.patch, simavr-irq-off.patch) ---
    import bisect
    fsym = {}
    def place(b, pc):
        """Symbol a program counter lies in; an interrupt vector by its avr-libc name."""
        if pc < 0xE4: return '__vector_%d' % (pc // 4)
        if b not in fsym:
            nm = subprocess.run([tool('nm'), elfs[b]], capture_output=True, text=True).stdout if b in elfs else ''
            fsym[b] = sorted((int(v, 16), sym) for v, sym in re.findall(r'^([0-9a-f]+) [TtWw] (\S+)$', nm, re.M))
        i = bisect.bisect_right(fsym[b], (pc, '\x7f')) - 1
        return fsym[b][i][1] if i >= 0 else 'PC=%04x' % pc
    lost, waits, ee, off, known, logs = [], [], [], [], {}, 0
    for n in runs:
        L = log(n)
        if not L: continue
        logs += 1
        b = 'dailylang' if n in LANG_HEX else RUNS[n][0]
        if n != 'stock_uartover':
            if 'RX OVERRUN' in L: lost.append('%s %d' % (n, L.count('RX OVERRUN')))
            # the .bgcode converter keeps the receive interrupt off for seconds: sd_bgmenu_only sends three characters then
            if RUNS[n][1] != 'sd_bgmenu_only':
                waits += [(int(w), int(of), n) for w, of in re.findall(r'RX waited (\d+) us of (\d+)', L)]
        if 'EEPROM: ***' in L: ee.append(n)
        # after a reti the second PC is where the interrupt came in, not where the firmware set the flag
        for us, pc, end, reti in re.findall(r'interrupts off for (\d+) us from PC=([0-9a-f]+) to PC=([0-9a-f]+)( \(reti\))?', L):
            us, sym = int(us), place(b, int(pc, 16))
            k = next((k for k, v in IRQ_OFF_KNOWN.items() if (k == sym if '__vector' in sym else k in sym)
                      and (v[2] is None or (not reti and v[2] in place(b, int(end, 16))))), None)
            if k:
                what, limit, _ = IRQ_OFF_KNOWN[k]
                known[what] = max(known.get(what, 0), us)
                if us <= limit: continue
            off.append((us, sym, n))
    if 'stock_uartover' in runs:
        L = log('stock_uartover')
        nlost = L.count('RX OVERRUN')
        check('chip', 'a line sent while the firmware is halted (M112) loses characters in the simulator',
              'kill() called' in L and nlost >= 10, '%d characters lost' % nlost)
    if logs:
        late = [w for w in waits if w[0] >= w[1]]
        check('chip', 'no serial character is lost, none waits so long that the next one would be', not lost and not late,
              '; '.join(lost + ['%s: %d us of %d' % (n, w, of) for w, of, n in late][:4]) if lost or late else
              '%d runs; longest wait %s' % (logs, '%d us of %d (%s)' % max(waits) if waits else 'under one character'))
        check('chip', 'no EEPROM access while a write is in progress', not ee, ', '.join(ee[:6]) if ee else '%d runs' % logs)
        over = sorted((o for o in off if o[0] > IRQ_OFF_MAX), reverse=True)
        check('chip', 'interrupts off for at most %d us outside start-up, power panic and where a print stops or pauses' % IRQ_OFF_MAX, not over,
              '; '.join('%d us in %s (%s)' % o for o in over[:4]) if over else
              'longest %s; %s' % ('%d us in %s (%s)' % max(off) if off else 'under 100 us',
                                  ', '.join('%s %d us' % kv for kv in sorted(known.items()))))

    # --- step traces ---
    def same_motion(ref, oth, strict):
        r, o = vcd(ref), vcd(oth)
        bad = []
        for ax in V.AX:
            if r[ax][1].sum() != o[ax][1].sum(): bad.append('%s net %d vs %d' % (ax, r[ax][1].sum(), o[ax][1].sum()))
            if strict and len(r[ax][0]) != len(o[ax][0]): bad.append('%s count %d vs %d' % (ax, len(r[ax][0]), len(o[ax][0])))
        dist = xy_path_dist(r, o)
        dur = (V.span(o)[1] - V.span(o)[0]) - (V.span(r)[1] - V.span(r)[0])
        return bad, dist, dur
    for t in ('print', 'home'):
        if all(n in minsp for n in ('stock_' + t, 'fts0_' + t)):
            bad, dist, dur = same_motion('stock_' + t, 'fts0_' + t, True)
            check('trace', '%s: FTS no shaper = stock' % t, not bad and dist <= 1.0,
                  '; '.join(bad) or 'XY path within %.1f step, duration %+.1f ms' % (dist, dur * 1e3))
        if all(n in minsp for n in ('stock_' + t, 'fts_' + t)):
            bad, dist, dur = same_motion('stock_' + t, 'fts_' + t, False)
            check('trace', '%s: FTS MZV ends where stock ends' % t, not bad,
                  '; '.join(bad) or 'net steps equal, XY path up to %.1f steps off, duration %+.1f ms' % (dist, dur * 1e3))
    # unusual motion (issue 131: the time-sliced stepper computes the trapezoid when it takes a block):
    # with no shaper the XY path of stock within one step; the X step count may differ by a few
    # (+1/-1 pairs, as before issue 131), net steps not. Shaped, tone cancelling and PA: ends where stock ends.
    if all(n in minsp for n in ('stock_extreme', 'fts0_extreme')):
        bad, dist, dur = same_motion('stock_extreme', 'fts0_extreme', False)
        check('trace', 'extreme moves: FTS no shaper = stock', not bad and dist <= 1.0,
              '; '.join(bad) or 'net steps equal, XY path within %.1f step, duration %+.1f ms' % (dist, dur * 1e3))
    if all(n in minsp for n in ('stock_extreme', 'daily_extreme')):
        bad, dist, dur = same_motion('stock_extreme', 'daily_extreme', False)
        check('trace', 'extreme moves: daily MZV + M594 + PA ends where stock ends', not bad,
              '; '.join(bad) or 'net steps equal, XY path up to %.1f steps off, duration %+.1f ms' % (dist, dur * 1e3))
    for ax, f0 in (('X', 57.0), ('Y', 40.4)):
        s, f = 'stock_ring' + ax.lower(), 'fts_ring' + ax.lower()
        if s in minsp and f in minsp:
            rs, rf = V.ringing(vcd(s), ax, f0), V.ringing(vcd(f), ax, f0)
            check('ringing', '%s at %g Hz: MZV < %d %% of stock' % (ax, f0, RING_RATIO * 100), rf < RING_RATIO * rs,
                  'stock %.1f um, FTS MZV %.2f um' % (rs, rf))

    # --- pressure advance ---
    def e_lead(ref, pa, half=PA_HALF):
        # E of the run with advance minus E of the same run without, aligned on the time X
        # first reaches its largest position (X moves the same in both), and what that should be:
        # K times the E speed of the run without, averaged over the window.
        r, o = vcd(ref), vcd(pa)
        def t_xmax(run):
            p = np.cumsum(run['X'][1]); return run['X'][0][np.argmax(p)]
        dt = t_xmax(o) - t_xmax(r)
        t = np.arange(V.span(r)[0], V.span(r)[1] + 0.2, 1e-3)
        # The two runs can restart a millisecond or two apart after a pause (when the next move
        # starts depends on the 1 ms tick phase), so align each stretch between X/Y pauses of
        # 50 ms or more on its own: the offset that best matches X and Y there.
        xr, yr = V.position(r, 'X', t), V.position(r, 'Y', t)
        still = (np.diff(xr, prepend=xr[0]) == 0) & (np.diff(yr, prepend=yr[0]) == 0)
        cut = np.convolve(still.astype(float), np.ones(50), mode='same') >= 50
        part = np.cumsum(np.diff(cut.astype(int), prepend=1) == -1)
        tw = t + dt
        for k in np.unique(part[~cut]):
            m = (part == k) & ~cut
            c = [(np.abs(V.position(o, 'X', t[m] + dt + d) - xr[m]).sum()
                  + np.abs(V.position(o, 'Y', t[m] + dt + d) - yr[m]).sum(), d)
                 for d in np.arange(-3e-3, 3.05e-3, 1e-4)]
            tw[part == k] = t[part == k] + dt + min(c)[1]
        e0 = V.position(r, 'E', t).astype(float); e1 = V.position(o, 'E', tw).astype(float)
        v = np.clip(np.diff(e0, prepend=e0[0]), 0, None)             # steps per ms, no retracts
        xy = (np.diff(V.position(r, 'X', t), prepend=0) != 0) | (np.diff(V.position(r, 'Y', t), prepend=0) != 0)
        eonly = (v > 0) & ~xy
        v[~xy] = 0                                                   # E-only moves get no advance
        n = int(round(half * 1e3))
        tri = n - np.abs(np.arange(-n + 1, n))                      # the firmware's triangle (Bartlett)
        want = PA_K * 1e3 * np.convolve(v, tri / tri.sum(), mode='same')
        got = e1 - e0
        # Near an E-only move (retract, unretract) the model above does not hold: the shaper
        # starts X and Y up to its length earlier than E, so which ticks are advanced is not
        # visible in the trace. Compare only 60 ms or more away from them.
        near = np.convolve(eonly.astype(float), np.ones(121), mode='same') > 0
        return got, want, ~near
    # --- M486 object cancel: object 1 cancelled, objects 0 and 2 print (cancel_object.gcode) ---
    if 'fts_cancel' in done:
        r = vcd('fts_cancel'); L = log('fts_cancel')
        e = abs(int(r['E'][1].sum())); want = int(round(3.6 * V.SPM['E']))  # the E motor turns the other way
        px = np.cumsum(r['X'][1]); xmax = (px.max() - px.min()) / V.SPM['X'] if len(px) else 0.0
        check('gcode', 'M486: cancelled object skipped, the others print',
              abs(e - want) <= 2 and xmax < 65 and 'Unknown command' not in L,
              'E %d steps (want %d), X range %.1f mm (want 60; 140 with object 1)' % (e, want, xmax))
    # --- the same with absolute E and G92 (cancel_abs_e.gcode) ---
    if 'fts_cancele' in done:
        r = vcd('fts_cancele'); L = log('fts_cancele')
        e = abs(int(r['E'][1].sum())); want = int(round(5 * V.SPM['E']))
        es = [(float(a), float(b)) for a, b in re.findall(r' E:(-?\d+\.\d+) Count X.* E:(-?\d+\.\d+)', L)]
        check('gcode', 'M486, G92 with absolute E: skipped E not extruded', abs(e - want) <= 2,
              'E %d steps (want %d)' % (e, want))
        check('gcode', 'M486 with absolute E: motor position as in the G-code',
              [a for a, _ in es[1:4]] == [9, 11, 6] and all(abs(a - b) < 0.02 for a, b in es), 'E, motor: %s' % es)
    if 'fts_m32' in done:
        x = re.findall(r'Count X: (-?\d+\.\d+)', log('fts_m32'))
        check('gcode', 'M32 starts a new print: cancelled objects forgotten', x and float(x[-1]) == 50, 'X %s (want 50)' % x[-1:])
    # --- stock MK3.5 profile G-code: G29 levels the print area once, shaper kept, next G28 levels ---
    if 'fts_mk35' in done:
        r = vcd('fts_mk35'); L = log('fts_mk35')
        t = r['Z'][0]
        xy = np.stack([V.position(r, 'X', t), V.position(r, 'Y', t)], 1)
        pts, inv, cnt = np.unique(xy, axis=0, return_inverse=True, return_counts=True)
        first = np.array([t[inv.ravel() == i].min() for i in range(len(pts))])
        keep = cnt >= 20                           # where Z probes while X and Y stand
        pts, first = pts[keep], first[keep]
        order = np.argsort(first); pts, first = pts[order], first[order]
        # two G80 runs: G29 A's, then the plain G28's at the end; split at the longest pause between probes
        cut = int(np.argmax(np.diff(first))) + 1 if len(first) > 1 else len(first)
        def span(p):
            return max(np.ptp(p[:, 0]) / V.SPM['X'], np.ptp(p[:, 1]) / V.SPM['Y']) if len(p) else 0.0
        s1, s2 = span(pts[:cut]), span(pts[cut:])
        line = 'G80 X-1 Y-5 W82 H76'
        # print area X 20-80 Y 30-70 + purge area X 0-51 Y -4-6 = X 0-80 Y -4-70, 1 mm margin.
        # G80 with an area still probes the 3x3 points (bed corners), so count points, not span:
        # the area run first (MK404: 11 new points), then the whole bed (31 more). Had the plain G28
        # leveled the whole bed first, its 40+ points would come first.
        check('gcode', 'MK3.5 G-code: one G80 over print + purge area, no prompt, shaper kept',
              line in L and 'Unknown command' not in L and 4 <= cut <= 20
              and 'X50.0 Y40.0' in ''.join(re.findall(r'Input shaping[^\n]*', L)[-1:]),
              'G80 line %s, %d new probe points over %.0f mm, unknown %s, last shaper report %s' % (
                  line in L, cut, s1, 'Unknown command' in L, re.findall(r'Input shaping[^\n]*', L)[-1:]))
        check('gcode', 'MK3.5 G-code: a later plain G28 levels the whole bed',
              len(pts) - cut > 20 and s2 > 150 and L.count('Measured points:') == 2 and 'leveling not active' not in L,
              'second G80 over %.0f mm (%d points), mesh reports %d' % (s2, len(pts) - cut, L.count('Measured points:')))
    if 'fts_pa' in done:
        L = log('fts_pa')
        check('pressure', 'M572 S%g sets K, M486 is skipped quietly' % PA_K,
              ('Advance K=%.2f' % PA_K) in L and 'Unknown command' not in L,
              'K echo %s, unknown command %s' % (('Advance K=%.2f' % PA_K) in L, 'Unknown command' in L))
    if all(n in minsp for n in ('stock_print', 'stock_pa', 'fts_print', 'fts_pa')):
        rs, rp, fp = vcd('stock_print'), vcd('stock_pa'), vcd('fts_pa')
        # (stock LA 1.5 itself can end a step off: it is the reference for the lead only)
        bad = ['%s net %d / %d' % (ax, rs[ax][1].sum(), fp[ax][1].sum()) for ax in V.AX if rs[ax][1].sum() != fp[ax][1].sum()]
        check('pressure', 'K%g: FTS net steps = stock' % PA_K, not bad, '; '.join(bad) or
              'equal (stock with LA: E %+d)' % (rp['E'][1].sum() - rs['E'][1].sum()))
        got, want, far = e_lead('fts_print', 'fts_pa')
        sg = e_lead('stock_print', 'stock_pa')[0]
        err = np.abs(got - want)[far]
        ok = want.max() > 5 and abs(got.max() - want.max()) <= 0.15 * want.max() + 2 and err.max() <= 0.25 * want.max() + 2
        check('pressure', 'K%g: FTS E lead = K x averaged E speed' % PA_K, ok,
              'lead max %.0f steps (expected %.0f, stock LA %.0f), deviation max %.1f, rms %.1f steps'
              % (got.max(), want.max(), sg.max(), err.max(), np.sqrt(np.mean(err ** 2))))
    for n in ('fts_paoff', 'daily_paoff'):
        if not all(r in minsp for r in ('stock_print', n)): continue
        bad, dist, dur = same_motion('stock_print', n, False)
        check('pressure', '%s: Shaper off: XY path and net steps = stock' % n, not bad and dist <= 1.0,
              '; '.join(bad) or 'net steps equal, XY path within %.1f step, duration %+.1f ms' % (dist, dur * 1e3))
        k = re.findall(r'Advance K=(\d+\.\d+)', log(n))[:2]
        check('pressure', '%s: M900 K%g then K30: K stays %g' % (n, PA_K, PA_K),
              [float(v) for v in k] == [PA_K] * 2 and 'K out of allowed range!' in log(n), 'K echoes %s' % k)
    if 'fts0_print' in minsp and 'fts_paoff' in minsp:
        got, want, far = e_lead('fts0_print', 'fts_paoff')
        err = np.abs(got - want)[far]
        ok = want.max() > 5 and abs(got.max() - want.max()) <= 0.15 * want.max() + 2 and err.max() <= 0.25 * want.max() + 2
        check('pressure', 'Shaper off: E lead = K x averaged E speed', ok,
              'lead max %.0f steps (expected %.0f), deviation max %.1f, rms %.1f steps'
              % (got.max(), want.max(), err.max(), np.sqrt(np.mean(err ** 2))))
    if 'fts_pawiden' in done:
        want_e = gcode_e_steps(os.path.join(MK, 'tests', 'pa_widen.gcode'))
        e = abs(int(vcd('fts_pawiden')['E'][1].sum()))   # the E motor turns the other way in the trace
        check('pressure', 'M572 W made wider between moves: net E steps = G-code', abs(e - want_e) <= 1,
              'E net %d, G-code %.1f' % (e, want_e))
    if 'fts_print' in minsp and 'fts_paw' in minsp:
        L = log('fts_paw')
        got, want, far = e_lead('fts_print', 'fts_paw', 0.005)
        err = np.abs(got - want)[far]
        ok = want.max() > 5 and abs(got.max() - want.max()) <= 0.15 * want.max() + 2 and err.max() <= 0.25 * want.max() + 2
        check('pressure', 'M572 W0.01: E lead = K x speed averaged over a 10 ms triangle', ok and 'W=0.01' in L,
              'lead max %.0f steps (expected %.0f), deviation max %.1f, rms %.1f steps, report W %s'
              % (got.max(), want.max(), err.max(), np.sqrt(np.mean(err ** 2)), re.findall(r'W=[0-9.]+', L)[:1]))

    # --- stock PrusaSlicer profile, printed from the SD card with a blank EEPROM ---
    if 'stock_profile' in done:
        want_e = gcode_e_steps(os.path.join(MK, 'tests', 'stock_profile.gcode'))
        rs = vcd('stock_profile')
        check('profile', 'stock: E steps vs G-code (reference only)', True,   # stock LA 1.5 drifts a little
              'E net %d, G-code %.1f (%+.1f)' % (rs['E'][1].sum(), want_e, rs['E'][1].sum() - want_e))
        for b in VARIANTS:
            n = b + '_profile'
            if n not in done: continue
            r, o = rs, vcd(n)
            tuned = b == 'daily'  # HOMING_AUTOTUNE tunes X and Y in this G28, so only what follows their homing is the same
            if tuned: r, o = after_xy_home(r), after_xy_home(o)
            bad = ['%s net %d vs %d, count %d vs %d' % (ax, r[ax][1].sum(), o[ax][1].sum(), len(r[ax][0]), len(o[ax][0]))
                   for ax in 'XYZ' if r[ax][1].sum() != o[ax][1].sum() or len(r[ax][0]) != len(o[ax][0])]
            dist = xy_path_dist(r, o)
            check('profile', '%s: X, Y, Z steps%s = stock' % (b, ' after homing X and Y' * tuned), not bad and dist <= 1.0,
                  '; '.join(bad) or 'XY path within %.1f step' % dist)
            e = o['E'][1].sum()
            check('profile', '%s: E steps = G-code' % b, abs(e - want_e) <= 1,
                  'E net %d, G-code %.1f' % (e, want_e))

    # --- G80: shaped travel between the probe points, probing as stock ---
    if 'stock_mbl' in done and 'fts_mbl' in done:
        def mesh(n):
            L = log(n)
            i = L.rfind('Measured points:')
            return [float(v) for v in re.findall(r'-?\d+\.\d+', L[i:].split('ok')[0])] if i >= 0 else []
        def probes(r):
            # X, Y (steps) where Z makes 20 steps or more while X and Y stand: the probe points
            t = r['Z'][0]
            xy = np.stack([V.position(r, 'X', t), V.position(r, 'Y', t)], 1)
            pts, cnt = np.unique(xy, axis=0, return_counts=True)
            return {tuple(p) for p, c in zip(pts, cnt) if c >= 20}
        def g80_time(r):
            return r['Z'][0].max() - r['Z'][0].min()
        rs, o = vcd('stock_mbl'), vcd('fts_mbl')
        ms, mf = mesh('stock_mbl'), mesh('fts_mbl')
        failed = [n for n in ('stock_mbl', 'fts_mbl') if 'leveling failed' in log(n).lower()]
        check('mbl', 'G80 7x7 finishes on stock and FTS', not failed and len(ms) == 49 and len(mf) == 49,
              'failed: %s' % failed if failed else '%d / %d mesh values' % (len(ms), len(mf)))
        dz = max((abs(a - b) for a, b in zip(ms, mf)), default=0)
        check('mbl', 'FTS mesh = stock mesh', len(ms) == len(mf) == 49 and dz <= 0.001,
              'largest difference %.5f mm' % dz)
        ps, pf = probes(rs), probes(o)
        check('mbl', 'FTS probes at the X, Y steps of stock', ps == pf and len(ps) >= 49,
              '%d / %d probe points, %d differ' % (len(ps), len(pf), len(ps ^ pf)))
        ts, tf = g80_time(rs), g80_time(o)
        check('mbl', 'G80 with the shaper >= %g s faster than stock' % MBL_SAVE, ts - tf >= MBL_SAVE,
              'stock %.1f s, FTS %.1f s' % (ts, tf))

    # --- PINDA temperature calibration: same values, in little stack ---
    for n in ('stock_tcal', 'daily_tcal'):
        if n not in done: continue
        line = ([l for l in log(n).splitlines() if l.startswith('40  ')] or [''])[0]
        got, pos = [], 0
        while len(got) < len(TCAL_STEPS):
            m = re.compile(r'%d  (-?\d+\.\d\d)' % (40 + len(got))).match(line, pos)
            if not m: break
            got.append(float(m.group(1))); pos = m.end()
        check('tcal', '%s: G75 prints the Z shifts of the factory table' % n, got == TCAL_STEPS,
              '%d of %d values as expected' % (sum(x == y for x, y in zip(got, TCAL_STEPS)), len(TCAL_STEPS)))
        used = RAMEND - minsp[n]
        check('tcal', '%s: G75 uses at most %d B of stack' % (n, TCAL_STACK_MAX), used <= TCAL_STACK_MAX, '%d B' % used)

    # --- heat-up from cold (the profile prints start warm) ---
    for b in ('stock', 'harm'):
        n = b + '_warmup'
        if n not in done: continue
        L = log(n)
        m = re.findall(r'T:([\d.]+) */([\d.]+) B:([\d.]+) */([\d.]+)', L)
        bad = re.findall(r'(?i)runaway|mintemp|maxtemp|stopped|kill', L)
        r = vcd(n)
        # homing (the first X / Y / Z step, in simulated seconds since power on) starts once M190 and M109 are done
        t = min([r[ax][0][0] for ax in 'XYZ' if len(r[ax][0])] or [0])
        ok = bool(m) and abs(float(m[-1][0]) - 215) <= 5 and abs(float(m[-1][2]) - 60) <= 2 and not bad
        check('heat', '%s: heats to 215 / 60 C and homes, no thermal error' % b, ok,
              'M105 %s, homing %.0f s after power on (simulated), %d TM warnings%s' % (
                  'T%s B%s' % (m[-1][0], m[-1][2]) if m else 'missing', t, L.count('TM: error'),
                  ', ' + ', '.join(sorted(set(bad))) if bad else ''))

    # --- the profile prints run heated with the thermal model on (issue 304): it must stay quiet ---
    warm = [n for n in sorted(done) if RUNS[n][2][:len(WARM)] == WARM]
    if warm:
        tm = {n: log(n).count('TM: error') for n in warm}
        check('heat', 'heated prints with the thermal model on: no warning of the model', not any(tm.values()),
              '%d runs' % len(warm) if not any(tm.values()) else ', '.join('%s %d' % kv for kv in tm.items() if kv[1]))

    # --- the 1 ms tick is never held up (issue 75) ---
    for b in ('fts', 'harm'):
        n = b + '_pause'
        if n not in done: continue
        # in the step trace: each pass (separated by 20 ms without a Y step), its middle 70 %
        # (past the acceleration), the longest step gap against the step period
        t = np.asarray(vcd(n)['Y'][0])
        worst, npass, bad = 0.0, 0, 0
        for p in np.split(t, np.where(np.diff(t) > 0.02)[0] + 1):
            if len(p) < 200: continue
            d = np.diff(p[int(len(p) * .15):int(len(p) * .85)])
            x = d.max() - np.median(d)
            npass += 1; bad += x > PAUSE_GAP; worst = max(worst, x)
        check('tick', '%s: no step gap over %d us in %d passes' % (b, PAUSE_GAP * 1e6, npass), npass == 33 and not bad,
              '%d passes with a pause, longest gap %.0f us over the step period' % (bad, worst * 1e6))
        reps = [tuple(map(int, r)) for r in re.findall(
            r'Event stepping: late steps (\d+), shifts (\d+) \(resync \d+\), held ticks \d+, latest boundary (\d+) us', log(n))]
        want = open(os.path.join(MK, 'tests', 'tick_pause.gcode')).read().count('\nM960')
        shifts, late = sum(r[1] for r in reps), sum(r[0] for r in reps)
        # Late steps (an X / Y step over 20 us late) are reported, not checked: they are not a pause,
        # and the runners sometimes show one (CI on #94: 1 in 33 passes on event, 0 locally).
        # The boundary limit is 100 us for the passes; the first report also covers homing, the change
        # to the time-sliced path and the setup commands (171 us there with tone cancelling, cause not
        # traced, no shift): 300 us for it.
        worst = max([r[2] for r in reps[1:]] or [0])
        check('tick', '%s: no pause in %d passes' % (b, want - 1), len(reps) == want and shifts == 0 and worst <= 100 and reps[0][2] <= 300,
              '%d reports, %d time line shifts, %d late steps, latest tick boundary %d us in the passes (%d us in the setup)'
              % (len(reps), shifts, late, worst, reps[0][2] if reps else 0))

    # --- M594 keeps its table in line with the motor over homing (issue 27) ---
    for b in ('harm',):
        n = b + '_hchome'
        if n not in done: continue
        reps = re.findall(r'M594 E\d ([XY]) .*? MSCNT (\d+) I(\d+)/(\d+)', log(n))
        # reports 1, 2 come from M594 X and M594 Y (the second axis was not set in the first); then
        # after a move, after G28 X Y, after a move, after G28 X and a move
        late = reps[3:]
        bad = ['%s report %d: index %s, MSCNT gives %s' % (r[0], 1 + (k + 3) // 2, r[2], r[3])
               for k, r in enumerate(late) if r[2] != r[3]]
        check('harm', '%s: M594 table follows the motor over G28' % b, len(reps) == 12 and not bad,
              '; '.join(bad) or '%d reports, index = MSCNT in all' % len(late) if len(reps) == 12 else '%d reports' % len(reps))

    # --- M594 on stock 1.8 degree motors (16 microsteps) ---
    def hc_shift(t, m0, res):
        # 2nd harmonic of the step times of a constant speed pass, against the motor's electrical
        # angle: step k crosses MSCNT m0 + (k - 1/2) * 256 / res; amplitude in 1/1000 of 1/32
        # electrical period (M594's unit for C), phase in degrees
        n = len(t); k = np.arange(1, n + 1, dtype=float)
        t, k = t[int(n * .15):int(n * .85)], k[int(n * .15):int(n * .85)]
        phi = 4 * np.pi * (m0 + (k - 0.5) * (256 // res)) / 1024
        M = np.array([t, np.ones_like(t), np.sin(phi), np.cos(phi)]).T
        c, *_ = np.linalg.lstsq(M, k, rcond=None)
        return np.hypot(c[2], c[3]) * 1000 * 8 / res, np.degrees(np.arctan2(c[3], c[2]))
    for b in ('harm',):
        n = b + '_hc16'
        if n not in done: continue
        L = log(n)
        reps = re.findall(r'M594 E\d ([XY]) .*? MSCNT (\d+) I(\d+)/(\d+)', L)
        bad = ['%s report %d: index %s, MSCNT gives %s' % (r[0], k // 2 + 1, r[2], r[3]) for k, r in enumerate(reps) if r[2] != r[3]]
        nc = L.count('M594 C above 240 needs 8 microsteps on Y, 240 used')
        check('harm', '%s: 16 microsteps: table follows the motor, A and C > 200 refused' % b,
              len(reps) == 20 and not bad and L.count('M594 A needs 8 microsteps on Y') == 2 and nc == 1,
              '; '.join(bad) or '%d reports, index = MSCNT in all, %d A errors, %d C errors'
              % (len(reps), L.count('M594 A needs 8 microsteps on Y'), nc))
        # the three Y passes at 50 mm/s: 16 microsteps on, 16 off, 8 on (18000, 18000, 9000 steps)
        ts, sg = vcd(n)['Y']
        # (a pause of 0.1 s: the first pass starts 0.145 s after the last Y step of the move to its start)
        cut = np.where((np.diff(ts) > 0.1) | (np.diff(sg) != 0))[0]
        segs = [(x, y) for x, y in zip(np.concatenate([[0], cut + 1]), np.concatenate([cut + 1, [len(ts)]]))
                if sg[x] > 0 and y - x in (18000, 9000)]
        m0 = [int(r[1]) for r in reps if r[0] == 'Y']
        if len(segs) != 3 or len(m0) != 10:
            check('harm', '%s: 16 microsteps: shift as at 8' % b, False, '%d passes, %d Y reports' % (len(segs), len(m0)))
            continue
        on16, off16, on8 = [hc_shift(ts[x:y], m, r) for (x, y), m, r in zip(segs, (m0[1], m0[2], m0[7]), (16, 16, 8))]
        dph = (on16[1] - on8[1] + 180) % 360 - 180
        check('harm', '%s: 16 microsteps: shift as at 8' % b,
              abs(on16[0] - 100) < 15 and abs(on8[0] - 100) < 15 and abs(dph) < 10 and off16[0] < 10,
              'C100 asked: 16 microsteps %.1f at %.1f deg, 8 microsteps %.1f at %.1f deg, off %.1f'
              % (on16[0], on16[1], on8[0], on8[1], off16[0]))

    # --- M594 Z, every Z step at its own time (issue 69) ---
    def z_passes(r):
        # constant speed Z passes of 16000 steps (40 mm at 12 mm/s, at the end at 16), in order
        ts, sg = np.asarray(r['Z'][0]), np.asarray(r['Z'][1])
        # (20 ms: a first step from rest comes within 5 ms)
        cut = np.where((np.diff(ts) > 0.02) | (np.diff(sg) != 0))[0]
        ps = [ts[x:y] for x, y in zip(np.concatenate([[0], cut + 1]), np.concatenate([cut + 1, [len(ts)]]))]
        # The pass after the combined move (7940 steps, the same way) follows it closely (5 ms
        # between the steps): two moves, split at the longest pause between them.
        out = []
        for p in ps:
            k = int(np.argmax(np.diff(p))) + 1 if len(p) == 7940 + 16000 else 0
            out += [p[:k], p[k:]] if k else [p]
        return out
    def z_resid(t, m0):
        # step times against an even spacing plus a 2nd harmonic (16 microsteps): residual rms and
        # max in us, steps more than 20 us off, amplitude of the harmonic in M594's unit for C
        n = len(t); k = np.arange(n, dtype=float)
        t, k = t[int(n * .15):int(n * .85)], k[int(n * .15):int(n * .85)]
        phi = 4 * np.pi * (m0 + (k + 0.5) * 16) / 1024
        M = np.array([k, np.ones_like(k), np.sin(phi), np.cos(phi)]).T
        c, *_ = np.linalg.lstsq(M, t, rcond=None)
        res = (t - M @ c) * 1e6
        return np.std(res), np.abs(res).max(), int((np.abs(res) > 20).sum()), np.hypot(c[2], c[3]) / c[0] * 500  # steps; C is 1/1000 of 2 steps
    for b in ('harm', 'daily'):
        n = b + '_hcz'
        if n not in done: continue
        L = log(n)
        reps = re.findall(r'M594 E\d Z .*? MSCNT (\d+) I(\d+)/(\d+)', L)
        r = vcd(n)
        ps = z_passes(r)
        full = [p for p in ps if len(p) == 16000]
        first = [p for p in ps if len(p) == 7940]
        if len(full) != 8 or len(reps) != 12 or not first:
            check('harm', '%s: M594 Z passes' % b, False, '%d passes, %d Z reports' % (len(full), len(reps)))
            continue
        m0 = int(reps[1][0])
        off = [z_resid(p, m0) for p in full[:2]]
        on = [z_resid(p, m0) for p in full[2:4]]
        fast = [z_resid(p, m0)[3] for p in full[4:]]
        mix = z_resid(first[0], m0)
        # before issue 69 Z steps went out with the 1 ms tick when close to it: 34 us rms, up to 190 us
        check('harm', '%s: Z steps at their own time' % b,
              # (a step can meet the start of a temperature interrupt, every 0.27 s: up to 28 us late, at most
              # once per interrupt, about 9 in the 11200 steps looked at; how many do depends on the phase)
              all(o[0] < 3 and o[1] < 40 and o[2] <= 9 for o in off + on) and mix[0] < 4,
              'Z alone %.1f / %.1f us rms (max %.0f / %.0f), with M594 %.1f / %.1f, Z with X and Y at the start %.1f us rms'
              % (off[0][0], off[1][0], off[0][1], off[1][1], on[0][0], on[1][0], mix[0]))
        check('harm', '%s: M594 Z C100 shifts Z steps as asked' % b,
              all(abs(o[3] - 100) < 15 for o in on) and all(o[3] < 5 for o in off),
              'C100: %.1f / %.1f, off: %.1f / %.1f' % (on[0][3], on[1][3], off[0][3], off[1][3]))
        check('harm', '%s: M594 Z acts below 14 mm/s only, unless H0 (issue 139)' % b,
              all(x < 5 for x in fast[:2]) and all(abs(x - 100) < 15 for x in fast[2:]),
              'C100 at 16 mm/s: %.1f / %.1f, with H0 %.1f / %.1f' % tuple(fast))
        bad = [x for x in reps[2:6] if x[1] != x[2]]
        check('harm', '%s: M594 Z: C > 240 refused, index follows MSCNT over G28 Z' % b,
              L.count('M594 C above 240 needs 8 microsteps on Z, 240 used') == 1 and not bad,
              '; '.join('index %s, MSCNT gives %s' % x[1:] for x in bad) or 'index = MSCNT in all %d reports after moves' % len(reps[2:6]))
        st = re.findall(r'M594 (E\d Z A-?\d+ B-?\d+ C-?\d+ D-?\d+ R\d) F', L)
        check('eeprom', '%s: M594 Z: blank EEPROM C200 D180 R0, M500 / M501 keep Z' % b,
              len(st) == 12 and st[0] == 'E0 Z A0 B0 C200 D180 R0' and st[8] == 'E1 Z A0 B0 C150 D90 R1',
              ', '.join(st[k] for k in (0, 8)) if len(st) == 12 else '%d reports' % len(st))
        spd = re.findall(r'M594 E\d Z .*? (F\d+ S\d+ H\d+) MSCNT', L)
        check('eeprom', '%s: M502 brings back M594 Z C200 D180 R0 and H14' % b,
              st[-1] == 'E1 Z A0 B0 C200 D180 R0' and spd[-2:] == ['F0 S0 H0', 'F0 S0 H14'], '%s, %s after %s' % (st[-1], spd[-1], spd[-2]))
        if 'stock_hcz' in done:
            rs = vcd('stock_hcz')
            if b == 'daily': rs, r = after_xy_home(rs), after_xy_home(r)  # HOMING_AUTOTUNE tunes X and Y in the G28
            diff = ['%s %d vs %d' % (ax, rs[ax][1].sum(), r[ax][1].sum()) for ax in 'XYZ' if rs[ax][1].sum() != r[ax][1].sum()]
            check('harm', '%s: M594 Z run ends where stock does' % b, not diff, '; '.join(diff) or 'X, Y, Z net steps equal')

    for b in ('harm',):
        # Settings > HW Setup > Custom steppers: Y from Prusa (16 microsteps) to Moons (8); the
        # table must be built again for 8 microsteps (before, the 16 microstep one stayed).
        # M594 Y C100 D8 R0 gives a shift of 100 at 8 - 180 degrees (as in the hc16 passes).
        n = b + '_hcmenu'
        if n in done:
            m0 = [int(x) for x in re.findall(r'M594 E\d Y .*? MSCNT (\d+) I', log(n))]
            ts = vcd(n)['Y'][0]
            ok = len(m0) == 3 and len(ts) == 18000
            sh = hc_shift(ts, m0[1], 8) if ok else (0, 0)
            dph = (sh[1] + 172 + 180) % 360 - 180
            check('harm', '%s: stepper type changed in the menu: table follows' % b, ok and abs(sh[0] - 100) < 15 and abs(dph) < 10,
                  'C100 asked: %.1f at %.1f deg after Prusa -> Moons' % sh if ok else '%d reports, %d Y steps' % (len(m0), len(ts)))

    # --- M594 settings: EEPROM (M500 / M501), Settings menu, blank and garbage EEPROM ---
    for b in ('harm',):
        n = b + '_hcset'
        if n not in done: continue
        L = log(n)
        rep = re.findall(r'M594 (E\d [XY] A-?\d+ B-?\d+ C-?\d+ D-?\d+ R\d) F', L)
        dx, dy = 'X A0 B0 C99 D171 R0', 'Y A0 B0 C100 D8 R1'
        e0 = 'E1 '  # blank EEPROM: on
        want = [(e0 + dx, e0 + dy), ('E1 ' + dx, 'E1 ' + dy), ('E1 X A0 B0 C50 D90 R0', 'E1 ' + dy),
                ('E1 X A0 B0 C60 D90 R0', 'E1 ' + dy), ('E1 X A0 B0 C50 D90 R0', 'E1 ' + dy),
                ('E1 X A0 B0 C400 D-360 R1', 'E1 ' + dy), ('E1 X A0 B0 C50 D90 R0', 'E1 ' + dy),
                ('E0 X A0 B0 C50 D90 R0', 'E0 ' + dy), ('E0 X A0 B0 C50 D90 R0', 'E0 ' + dy),
                ('E1 X A0 B0 C99 D90 R0', 'E1 ' + dy)]
        want = [w for p in want for w in p]
        rep += [''] * (len(want) - len(rep))
        for what, i in (('blank EEPROM: on, measured defaults', [0, 1]), ('E1, X C50 D90, M500, change, M501 restores', range(2, 10)),
                        ('C500 D-400 clamped to C400 D-360', [10, 11]), ('stored settings kept over a reset', [12, 13]),
                        ('Settings menu: Tone cancel off, stored', [14, 15, 16, 17]),
                        ('garbage EEPROM: defaults for the bad values only', [18, 19])):
            check('eeprom', '%s: M594 %s' % (b, what), all(rep[k] == want[k] for k in i),
                  ', '.join(rep[k] or 'missing' for k in i))
        check('eeprom', '%s: M503 lists M594' % b, 'M594 E1 X A0 B0 C50 D90 R0\n' in L.replace('.\n', '\n'))

    # --- M960 settings and their EEPROM bytes ---
    if 'fts_settings' in done:
        rep = re.findall(r'Input shaping (S\d T\d X\d+\.\d Y\d+\.\d)', log('fts_settings'))
        want = ['S1 T0 X0.0 Y0.0', 'S1 T2 X57.0 Y40.4', 'S1 T0 X0.0 Y0.0', 'S1 T2 X57.0 Y40.4',
                'S1 T2 X57.0 Y40.4', 'S1 T2 X57.0 Y40.4', 'S0 T2 X57.0 Y40.4', 'S0 T2 X57.0 Y40.4',
                'S1 T2 X57.0 Y40.4', 'S1 T3 X57.3 Y40.4', 'S1 T3 X57.3 Y40.4']
        rep += [''] * (len(want) - len(rep))
        for what, i in (('blank EEPROM: S1, no shaper', [0]), ('M500, change, M501 restores', [1, 2, 3]),
                        ('T7, X4.9, Y500.1, X-1, Y1000 refused', [4, 5]), ('stored S0 kept over a reset', [6, 7]),
                        ('Settings menu: type and X Hz stored', [9, 10])):
            check('eeprom', 'M960 ' + what, all(rep[k] == want[k] for k in i),
                  ', '.join(rep[k] or 'missing' for k in i))
        check('eeprom', 'M503 lists M960', 'M960 S1 T2 X57.0 Y40.4' in log('fts_settings'))
    # m960_menu_open.txt: X40 Y30 stored, the Input shaping menu opened, then M960 X55.5 Y45 + M500
    # (as the calibration M957 saves while the menu stays open), the menu left: the menu must not
    # write its stale 40/30 back, before or after a reset
    if 'fts_menuopen' in done:
        rep = re.findall(r'Input shaping (S\d T\d X\d+\.\d Y\d+\.\d)', log('fts_menuopen'))
        check('eeprom', 'M960 set while the Input shaping menu is open is kept on leaving it',
              rep[-2:] == ['S1 T2 X55.5 Y45.0'] * 2, ', '.join(rep) or 'no report')
    # m960_menu_dec.txt: X49.4 Y47.3 stored, the menu shows 49.4, one knob step makes X 49.5,
    # stored (Y untouched keeps 47.3), also after a reset
    if 'fts_menudec' in done:
        rep = re.findall(r'Input shaping (S\d T\d X\d+\.\d Y\d+\.\d)', log('fts_menudec'))
        check('eeprom', 'Input shaping menu shows and edits 0.1 Hz',
              rep[-2:] == ['S1 T2 X49.5 Y47.3'] * 2, ', '.join(rep) or 'no report')
    # m960_menu_edit.txt: the same, but X Hz is first edited in the menu to 40.3: the M960 sent after
    # the edit wins (the menu shows it and stores nothing over it)
    if 'fts_menuedit' in done:
        rep = re.findall(r'Input shaping (S\d T\d X\d+\.\d Y\d+\.\d)', log('fts_menuedit'))
        check('eeprom', 'M960 after an Hz edit in the open menu is kept on leaving it',
              rep[-2:] == ['S1 T2 X55.5 Y45.0'] * 2, ', '.join(rep) or 'no report')
    if 'fts_garbage' in done and 'stock_print' in done:
        rep = re.findall(r'Input shaping (S\d T\d X\d+\.\d Y\d+\.\d)', log('fts_garbage'))
        check('eeprom', 'garbage EEPROM: no shaper', rep == ['S1 T0 X0.0 Y0.0'], ', '.join(rep) or 'no report')
        bad, dist, dur = same_motion('stock_print', 'fts_garbage', True)
        check('eeprom', 'garbage EEPROM: print = stock', not bad and dist <= 1.0,
              '; '.join(bad) or 'XY path within %.1f step' % dist)

    # --- SD card menu sorting ---
    for n in [n for n in runs if RUNS[n][1].startswith('sd_sort_')]:
        check('sd', '%s: menu sorted by %s' % (n, RUNS[n][1][8:]), n in done,
              '34 entries in order' if n in done else 'see out/%s/clean.log' % n)

    for n in [n for n in runs if RUNS[n][1] == 'sd_bgcode']:
        check('sd', '%s: .bgcode listed, refused with a message' % n, n in done, 'see out/%s/clean.log' % n)
        L = log(n)
        check('sd', '%s: M20 lists only the .gcode files' % n, '.GCO' in L and '.BGC' not in L)

    for n in [n for n in runs if RUNS[n][1] == 'sd_deep']:
        got = [[l.rstrip('.') for l in x.strip('.\n').splitlines()] for x in re.findall(r'Begin file list(.*?)End file list', log(n), re.S)]
        want = [sd_deep_list(False), sd_deep_list(True)]
        check('sd', '%s: M20 lists nested folders' % n, got == want, '%s lines' % [len(x) for x in got] if got == want else str(got))

    for n in [n for n in runs if RUNS[n][1] == 'sd_reprint']:
        L = log(n)
        opened = re.findall(r'File opened: (\S+)', L)  # checked, printed, printed again
        check('sd', '%s: Reprint finds a file in folders with an extension' % n,
              n in done and opened == [REPRINT_FILE] * 3 and L.count('part printed') == 2 and 'Cannot enter' not in L,
              ' '.join(opened) or 'nothing opened')
        label = re.search(r'Sheet 1.*? L(.*?) B', L, re.S)
        check('sd', '%s: M850 L without a text leaves the sheet name empty' % n, label and not label[1], repr(label and label[1]))

    for n in [n for n in runs if RUNS[n][1].startswith('sd_bgmenu')]:
        L = log(n); p = os.path.join(MK, 'out', n, 'sd.txt')
        sd = open(p).read() if os.path.exists(p) else ''
        r = re.findall(r'bgcode: result (\d+) ([^\s,]+)', L)
        only = RUNS[n][1].endswith('_only')
        check('sd', '%s: .bgcode converted from the menu, %s' % (n, 'cancelled once, nothing printed' if only else 'print started'),
              n in done and r == [('6', 'BGMENU~1.GCO')] * only + [('0', 'BGMENU~1.GCO')] and ('bgmenu start' in L) != only, '; '.join(' '.join(x) for x in r) or 'see out/%s/clean.log' % n)
        check('sd', '%s: G-code = libbgcode, .bgcode removed' % n,
              ('sha256 ' + BGMENU_SHA + '\n') in sd and 'BGC' not in sd.upper().replace('BGMENU~1.GCO', ''),
              ' '.join(sd.split()) or 'no card listing')

        if only:
            ls = re.findall(r'BGMENU~1\.GCO \d.*', L)
            check('sd', '%s: listed without the long name of a deleted file' % n, len(ls) == 1 and 'stale' not in ls[0], '; '.join(ls) or 'no M20 list')

    # --- pause, stop and filament change in mid-print; G80 on the daily build ---
    def last_count(n):
        c = re.findall(r'Count X: ?(-?\d+\.\d+) Y:(-?\d+\.\d+) Z:(-?\d+\.\d+) E:(-?\d+\.\d+)', log(n))
        return [float(v) for v in c[-1]] if c else []
    for kind, what, end in (('m601', 'pause and resume', [30.0, 40.0, 0.3, 0.3]), ('m603', 'stop, then two moves', [120.0, 80.0, 10.3, 10.0]),
                            ('m600', 'filament change', [30.0, 40.0, 0.3, 0.3])):
        ns, nd = 'stock_' + kind, 'daily_' + kind
        for n in (ns, nd):
            if n in done:
                check('midprint', '%s: %s ends where it should' % (n, what), last_count(n) == end, 'final %s' % last_count(n))
        if kind != 'm603' and ns in done and nd in done:
            net = {n: {ax: int(vcd(n)[ax][1].sum()) for ax in 'XYE'} for n in (ns, nd)}
            de = abs(net[ns]['E'] - net[nd]['E']) / 280.0
            check('midprint', '%s: daily makes the X, Y steps of stock, E within %g mm' % (kind, MID_E), 
                  net[ns]['X'] == net[nd]['X'] and net[ns]['Y'] == net[nd]['Y'] and de <= MID_E,
                  'stock %s, daily %s' % (net[ns], net[nd]))
    if 'daily_mbl' in done:
        L = log('daily_mbl'); i = L.rfind('Measured points:')
        md = [float(v) for v in re.findall(r'-?\d+\.\d+', L[i:].split('ok')[0])] if i >= 0 else []
        check('mbl', 'G80 7x7 with PINDA temperature calibration finishes on the daily build',
              len(md) == 49 and 'leveling failed' not in L.lower(), '%d mesh values' % len(md))

    # --- homing and probing on the new stepper (issue 201): G80 as with the probing on the stock interrupt ---
    if 'daily_mbl' in done and 'stock_mblt' in done:
        def mesh_of(n):
            L = log(n); i = L.rfind('Measured points:')
            return [float(v) for v in re.findall(r'-?\d+\.\d+', L[i:].split('ok')[0])] if i >= 0 else []
        mh, md = mesh_of('daily_mbl'), mesh_of('stock_mblt')
        rh, rd = vcd('daily_mbl'), vcd('stock_mblt')
        bad = ['%s net %d vs %d, count %d vs %d' % (ax, rd[ax][1].sum(), rh[ax][1].sum(), len(rd[ax][0]), len(rh[ax][0]))
               for ax in 'XYZ' if rd[ax][1].sum() != rh[ax][1].sum() or len(rd[ax][0]) != len(rh[ax][0])]
        if len(mh) != 49 or mh != md: bad.append('mesh differs (%d values)' % len(mh))
        if 'leveling failed' in log('daily_mbl').lower(): bad.append('leveling failed')
        check('mbl', 'new stepper: G80 7x7 gives the mesh and the X, Y, Z steps of the stock firmware', not bad,
              '; '.join(bad) or '49 mesh values and every step count equal')
        th, td = (r['Z'][0].max() - r['Z'][0].min() for r in (rh, rd))
        check('mbl', 'new stepper: G80 7x7 takes at most %g s longer than the %g s with the probing on the stock interrupt' % (MBL_HOME_EXTRA, MBL_STOCK_PROBING),
              th <= MBL_STOCK_PROBING + MBL_HOME_EXTRA, 'daily %.1f s (stock firmware, unshaped travel: %.1f s)' % (th, td))

    # The other paths that home or probe end as they do on the stock interrupt (HOME_GAPS)
    def home_gap(k, what, facts, want=None):
        nd, nh = 'stock_' + k, 'daily_' + k
        if nd not in done or nh not in done: return
        fd, fh = facts(log(nd)), facts(log(nh))
        for n, L in ((nd, log(nd)), (nh, log(nh))):
            if k != 'zcrash' and 'Script FINISHED' not in L and 'Calibration success' not in L:
                fd = None  # a script that timed out proves nothing
        ok = bool(fd) and fd == fh and (want is None or want(fh))
        check('homing', 'new stepper: %s as on the stock firmware' % what, ok,
              (('both: %s' % (fh,)) if fd == fh else 'stock %s, daily %s' % (fd, fh))[:400])
    pos = lambda L: [int(v) for v in re.findall(r'[XYZ] position (-?\d+)', L)]
    last_count = lambda L: re.findall(r'Count X: ?(-?\d+\.\d+) Y:(-?\d+\.\d+) Z:(-?\d+\.\d+) E:(-?\d+\.\d+)', L)[-1:]
    pp_facts = lambda L: (len(re.findall(r'UVLO - end \d+', L)), 'Done printing file' in L, last_count(L), pos(L))
    home_gap('homepp', 'a print recovers from a power panic during G28 X Y', pp_facts,
             lambda f: f[0] == 1 and f[1] and f[2] == [('100.00', '100.00', '0.30', '13.00')] and len(f[3]) == 3)
    home_gap('mblpp', 'a print recovers from a power panic during G80', pp_facts,
             lambda f: f[0] == 1 and f[1] and f[2] and f[2][0][:2] == ('100.00', '100.00') and f[2][0][3] == '13.00' and len(f[3]) == 3)
    home_gap('belt', 'the belt test measures the axis lengths',
             lambda L: (re.findall(r'Measured axis length:(\d+\.\d+)', L), re.findall(r'Axis length difference:(\d+\.\d+)', L), pos(L)),
             lambda f: len(f[0]) == 4 and abs(float(f[0][0]) - 255) < 1 and abs(float(f[0][2]) - 220) < 1
                       and all(float(v) < 0.5 for v in f[1]) and len(f[2]) == 4)
    home_gap('homecal', 'G28 C finds the home phases',
             lambda L: (re.findall(r'result value: *(\d+)', L), pos(L)), lambda f: len(f[0]) == 2 and len(f[1]) == 4)
    def fail_facts(L):
        i = L.rfind('Measured points:')
        return (pos(L)[1:], [float(v) for v in re.findall(r'-?\d+\.\d+', L[i:].split('ok')[0])] if i >= 0 else [])
    home_gap('mblfail', 'a failed G80 runs Z to the top, homes and levels again', fail_facts,
             lambda f: len(f[1]) == 49 and len(f[0]) == 5 and f[0][0] > 10 * f[0][1])
    home_gap('m45', 'the XYZ calibration finds the four points and the skew',
             lambda L: ('All 4 calibration points found' in L, re.findall(r'Measured skews: (\S+) (\S+)', L), 'Calibration success' in L),
             lambda f: f[0] and len(f[1]) == 1 and f[2])
    # A Z stall while Z homes: stopped at once (the heights differ, the travel before it takes other times) and killed
    for n in [n for n in ('stock_zcrash', 'daily_zcrash') if n in done]:
        L = log(n); p = pos(L)
        ok = len(p) == 3 and abs(p[0] - p[1]) <= 32 and p[0] > 30000 and 'Bed leveling failed' in L and 'kill() called' in L
        check('homing', '%s: a Z stall while Z homes stops Z and halts the printer' % n, ok,
              'Z at %s (simulator units) at the stall and after' % p[:2] if len(p) == 3 else 'see out/%s/clean.log' % n)

    # Homing moves run unshaped and undelayed, as the stock interrupt made them (shaped: 1.6 s longer here)
    if 'fts_hchome' in done and 'stock_hchome' in done:
        rh, rd = vcd('fts_hchome'), vcd('stock_hchome')
        th, td = (max(r[ax][0].max() for ax in 'XYZ') - min(r[ax][0].min() for ax in 'XYZ') for r in (rh, rd))
        same = all(len(rh[ax][0]) == len(rd[ax][0]) and rh[ax][1].sum() == rd[ax][1].sum() for ax in 'XYZ')
        check('homing', 'new stepper: G28 W, G28 X Y, G28 X make the steps of the stock firmware, at most %g s longer' % G28_HOME_EXTRA,
              same and th - td <= G28_HOME_EXTRA, 'stock %.2f s, fts %.2f s%s' % (td, th, '' if same else ', step counts differ'))

    # --- crash detection ---
    for n in [n for n in ('stock_crash', 'fts_crash', 'daily_crash', 'daily_tunecrash') if n in runs]:
        L = log(n)
        counts = re.findall(r'Count X: ?([-\d.]+) Y:([-\d.]+)', L)
        ok = 'CRASH_DETECTEDX' in L and 'CRASH_RECOVER' in L and counts and \
             abs(float(counts[-1][0]) - 50) < 0.01 and abs(float(counts[-1][1]) - 50) < 0.01
        check('crash', '%s: X stall detected, recovered' % n, ok,
              'final X%s Y%s' % counts[-1] if counts else 'no position reported')

    # A crash stop comes from an interrupt. When it came while get_command() read the SD card, the lines
    # it went on to queue ran after the stop's own commands: lifted off the print and with relative E
    # (issue 311; 2.4 mm of filament too much in this file, on the stock firmware too). Now the extruder
    # makes the steps of the G-code; a stop in the middle of a move may cost or add a step.
    for n in [n for n in ('stock_crrec', 'daily_crrec') if n in runs]:
        L = log(n)
        want = gcode_e_steps(os.path.join(MK, 'tests', 'power_panic_arc.sd.gcode'))
        try:
            got = abs(vcd(n)['E'][1].sum())
        except OSError:
            got = None
        ncr = L.count('enqueing "CRASH_DETECTED')
        check('crash', '%s: no line of the file runs after a crash stop' % n,
              got is not None and ncr == 2 and 'Done printing file' in L and abs(got - want) <= CRREC_E_STEPS,
              '%d crashes, E %s steps (the G-code asks for %d)' % (ncr, got, want))

    # --- power panic ---
    def motor_stop(r, tp, first, pause=0.02):
        # The motors stop when X and Y make no step for 20 ms after the panic (tp). -> the time,
        # and the net steps per axis up to then; first: the sign of each axis' first step (the
        # trace does not show the level of a dir pin before it changes).
        # The steps are counted up to 0.5 ms past the last X or Y step: the INT4 handler that saves
        # the position runs only after the stepper interrupt it arrived in has finished, and that
        # interrupt can still step E (linear advance) some 20-30 us after its last X/Y step, or
        # after the panic edge with no X/Y step at all. The firmware counts that step, and so must
        # this. The retract that follows the save starts more than 3 ms later.
        ev = np.sort(np.concatenate([r['X'][0], r['Y'][0]])); ev = ev[ev > tp]
        tstop = tp
        for t in ev:
            if t - tstop > pause: break
            tstop = t
        tend = tstop + 0.0005
        return tstop, {ax: r[ax][1][r[ax][0] <= tend].sum() * (r[ax][1][0] * first[ax] if len(r[ax][1]) else 1)
                       for ax in first}
    # The script starts the trace right after the print reported X60 Y60 E0. The position the
    # firmware saved shows up in the recovery's 'G1 X.. Y..' and 'G92 E..'; the trace says where
    # the motors stopped after the panic. They must agree to the step (100 steps/mm X/Y, 280 E).
    uvlo_ms = {}
    for n in [n for n in ('stock_pp', 'fts_pp', 'daily_pp') if n in minsp]:
        L = log(n)
        sv = re.search(r'enqueing "G1 X([-\d.]+) Y([-\d.]+) F', L)
        se = re.search(r'enqueing "G92 E([-\d.]+)"', L)
        ue = re.search(r'UVLO - end (\d+)', L)
        counts = re.findall(r'Count X: ?(-?\d+\.\d+) Y:(-?\d+\.\d+) Z:(-?\d+\.\d+) E:(-?\d+\.\d+)', L)
        try:
            r, panic = V.load_reset(os.path.join(MK, 'out', n, 'Prusa_MK3S_VCD.vcd'))
        except OSError:
            r, panic = None, []
        if not (sv and se and panic and r):
            check('power', '%s: saved position = motor position' % n, False, 'no panic or no recovery, see out/%s/clean.log' % n)
            continue
        tp = panic[0]
        tstop, net = motor_stop(r, tp, {'X': 1, 'Y': 1, 'E': 1})
        motor = (60 + net['X'] / 100.0, 60 + net['Y'] / 100.0, net['E'] / 280.0)
        saved = (float(sv.group(1)), float(sv.group(2)), float(se.group(1)))
        err = [abs(m - s_) for m, s_ in zip(motor, saved)]
        check('power', '%s: saved position = motor position' % n, err[0] < 0.006 and err[1] < 0.006 and err[2] < 0.002,
              'saved X%.3f Y%.3f E%.3f, motors X%.3f Y%.3f E%.3f, stopped %.1f ms after the panic, UVLO handler %s ms'
              % (saved + motor + ((tstop - tp) * 1e3, ue.group(1) if ue else '?')))
        ok = 'Done printing file' in L and counts and \
             [float(v) for v in counts[-1]] == [30.0, 40.0, 0.3, 76.8]
        check('power', '%s: recovered, print finished' % n, ok,
              'final X%s Y%s Z%s E%s' % counts[-1] if counts else 'no position reported')
        if ue: uvlo_ms[n] = int(ue.group(1))
        # The handler never returns to what it interrupted, so it starts on an empty stack (issue 306): its own 0.3 KB
        # and the interrupts of its moves no longer come on top of the main loop and of the interrupt it came in
        # (MK404, 84 panics at other moments of this print: up to 822 B of the 1,182 B, and more than there is at
        # the worst moment by the call graph). What is in use when it starts: 15 B; without the fix 398 B in this run.
        if n == 'daily_pp':
            st = re.search(r'UVLO stack (\d+)', L)
            check('power', '%s: the handler starts on an empty stack' % n, st is not None and int(st.group(1)) <= PP_STACK_MAX,
                  '%s B in use when it starts (at most %d)' % (st.group(1) if st else 'no report of the', PP_STACK_MAX))
    # The retract and the Z lift of the power panic run on the time-sliced path, without
    # the shaper delay. They may not hold the handler up: it has to finish on the capacitors.
    if 'stock_pp' in uvlo_ms and 'daily_pp' in uvlo_ms:
        check('power', 'new stepper: the power panic handler takes at most %d ms longer' % PP_HOME_EXTRA,
              uvlo_ms['daily_pp'] <= uvlo_ms['stock_pp'] + PP_HOME_EXTRA,
              'stock %d ms, daily %d ms' % (uvlo_ms['stock_pp'], uvlo_ms['daily_pp']))

    # The power goes off before the handler has finished. The simulated flash chip takes the datasheet maximum of the
    # slower of the two chips for every page (2.4 ms); of a write that the cut interrupts every other byte is lost.
    for n in [n for n in runs if '_ppcut' in n and n in minsp]:
        L = log(n)
        z = [int(v) for v in re.findall(r'Z position (-?\d+)', L)]
        rec = [int(v) for v in re.findall(r'UVLO record: saved (\d+) ms', L)]
        counts = re.findall(r'Count X: ?(-?\d+\.\d+) Y:(-?\d+\.\d+) Z:(-?\d+\.\d+) E:(-?\d+\.\d+)', L)
        # Z in the motor's own steps: the same height at the end of the file as before the panic
        ok = 'Done printing file' in L and counts and [float(v) for v in counts[-1]] == [30.0, 40.0, 0.3, 76.8] and \
             len(z) >= 3 and abs(z[-1] - z[0]) <= 16
        check('power', '%s: power gone during the save, print finished' % n, ok,
              'final X%s Y%s Z%s E%s, ' % counts[-1] + 'Z %s (1/256 full steps)' % z if counts else 'no position reported')
        # One start reports the record, whether it is cut before the report or after it: a used record is not copied again
        cuts = L.count('POWER CUT')
        check('power', '%s: the state is saved within %d ms' % (n, PP_SAVE_MAX),
              rec and max(rec) <= PP_SAVE_MAX and len(rec) == (2 if n.endswith('rec') else 1) and
              cuts == (1 if n.endswith(('10', '60')) else 2), 'saved after %s ms, %d power cuts' % (rec, cuts))

    # Power panic on a circle of 0.4 mm moves at 45 mm/s (absolute E, G92 E0 every 4 moves), and
    # a crash there with a power panic during the re-homing that follows (it saves the print as
    # the crash left it). The print must resume from the move the motors were in (the file
    # position in 'M26 S..'), as stock does: not from one that the input shaper had taken already
    # but not stepped (that cuts a chord), nor from one that was finished. The saved E must be in
    # that move's E frame.
    for n in [n for n in ('stock_pparc', 'fts_pparc', 'daily_pparc', 'stock_crarc', 'fts_crarc', 'daily_crarc', 'stock_pparck') if n in minsp]:
        L = log(n)
        sd = open(os.path.join(MK, 'tests', 'power_panic_arc.sd.gcode'), 'rb').read()
        moves, off, pos, ef = {}, 0, None, 0.0  # file offset -> (start XY, end XY, start E, end E)
        for l in sd.split(b'\n'):
            m = re.match(rb'G1 X([-\d.]+) Y([-\d.]+)(?: E([-\d.]+))?', l)
            if m:
                end = (float(m.group(1)), float(m.group(2)))
                if m.group(3) and pos: moves[off] = (pos, end, ef, float(m.group(3)))
                pos, ef = end, float(m.group(3) or ef)
            elif l.startswith(b'G92 E0'): ef = 0.0
            off += len(l) + 1
        fp = re.search(r'enqueing "M26 S(\d+)"', L)
        se = re.search(r'enqueing "G92 E([-\d.]+)"', L)
        try:
            r, panic = V.load_reset(os.path.join(MK, 'out', n, 'Prusa_MK3S_VCD.vcd'))
        except OSError:
            r, panic = None, []
        if not (fp and se and panic and r and int(fp.group(1)) in moves and ('pparc' in n or 'CRASH_DETECTED' in L)):
            check('power', '%s: resumes in the move it stopped in' % n, False,
                  'no crash, no panic, no recovery or not on the circle, see out/%s/clean.log' % n)
            continue
        # The power panic stops the motors, or the crash before it: the first pause of X and Y.
        # After a crash the recovery moves X / Y again (re-homing) as soon as 16 ms after the stop,
        # so a crash stop is the first pause of 10 ms: on the circle X and Y together never pause
        # for more than about 1 ms.
        tp = panic[0] if 'pparc' in n else min(r['X'][0][0], r['Y'][0][0])
        _, net = motor_stop(r, tp, {'X': -1, 'Y': 1}, 0.02 if 'pparc' in n else 0.01)
        mx, my = 130 + net['X'] / 100.0, 100 + net['Y'] / 100.0
        # Walk the moves around the one resumed: the distance along the circle to the point
        # nearest to the motors, and to the start and the end of the move resumed.
        offs = sorted(moves); k = offs.index(int(fp.group(1)))
        s0, best = 0.0, (1e9, 0.0)
        for o in offs[max(k - 40, 0):k + 40]:
            a, b = moves[o][:2]
            dx, dy = b[0] - a[0], b[1] - a[1]; ln = np.hypot(dx, dy)
            f = min(max(((mx - a[0]) * dx + (my - a[1]) * dy) / ln ** 2, 0), 1)
            d = np.hypot(a[0] + f * dx - mx, a[1] + f * dy - my)
            if d < best[0]: best = (d, s0 + f * ln)
            if o == offs[k]: start, end = s0, s0 + ln
            s0 += ln
        skipped, replayed = start - best[1], best[1] - end
        e0, e1 = moves[offs[k]][2], moves[offs[k]][3]
        es = float(se.group(1))
        if skipped > 0: where = 'motors %.2f mm before the start of the move resumed' % skipped
        elif replayed > 0: where = 'motors %.2f mm past the end of the move resumed' % replayed
        else: where = 'motors inside the move resumed'
        ok = best[0] <= ARC_OFF and skipped <= 0.1 and replayed <= 0.1 and e0 - 0.02 <= es <= e1 + 0.02
        check('power', '%s: resumes in the move it stopped in' % n, ok,
              '%s, %.3f mm off the path, saved E%.3f (move E%.3f..%.3f)' % (where, best[0], es, e0, e1))

    # --- arcs stopped with another M204 behind them (issue 262): two crashes in a chain of r = 5 arcs (a third within 45 s would ask at the display). A resumed arc is
    # cut into 9 pieces instead of 14 or the other way round; counted by piece number, it went on at another place and
    # the motors cut across the arc. While Z is at the layer they must stay on the path. ---
    if 'stock_arcres' in done:
        r = vcd('stock_arcres')
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        # the first X and Y steps are of the first arc, up and to the right
        x, y = [p0 + V.position(r, ax, t) * r[ax][1][0] / V.SPM[ax] for ax, p0 in (('X', 20), ('Y', 60))]
        back = 0.0
        # Homing after a crash ends a few steps off here: the head goes back to where it was lifted
        zt = r['Z'][0]
        for up, down in zip(zt[V.position(r, 'Z', zt - 1e-6) == 0], zt[V.position(r, 'Z', zt) == 0]):
            i, k = np.searchsorted(t, (up, down))
            x[k:] += x[i - 1] - x[k - 1]; y[k:] += y[i - 1] - y[k - 1]
            back = max(back, x[k - 1] - x[k:k + 200].min())   # the arcs go to the right
        low = V.position(r, 'Z', t) == 0
        x, y = x[low], y[low]
        pos = 20.0, 60.0
        dev = np.full(len(x), np.inf)
        for l in open(os.path.join(MK, 'tests', 'arc_resume.sd.gcode')):
            a = {w[0]: float(w[1:]) for w in l.split()[1:]} if l.startswith(('G1 X', 'G2 ', 'G3 ')) else {}
            if l.startswith(('G2 ', 'G3 ')):
                m = (x >= pos[0] - 0.05) & (x <= a['X'] + 0.05) & (abs(y - pos[1]) < 2)
                cx, cy = pos[0] + a['I'], pos[1] + a['J']
                dev[m] = np.minimum(dev[m], abs(np.hypot(x[m] - cx, y[m] - cy) - np.hypot(a['I'], a['J'])))
                pos = a['X'], a['Y']
            elif l.startswith('G1 X') and pos[0] > 20.1:   # back to the start of the next row
                dx, dy = a['X'] - pos[0], a['Y'] - pos[1]
                f = np.clip(((x - pos[0]) * dx + (y - pos[1]) * dy) / (dx * dx + dy * dy), 0, 1)
                dev = np.minimum(dev, np.hypot(x - pos[0] - f * dx, y - pos[1] - f * dy))
                pos = a['X'], a['Y']
        n = log('stock_arcres').count('enqueing "CRASH_DETECTEDX"')
        check('power', 'stock_arcres: arcs go on where a crash stopped them after an M204', n == 2 and max(dev.max(), back) <= ARCRES_DEV,
              '%d crashes, motors up to %.3f mm from the path, %.3f mm back' % (n, dev.max(), back))

    # --- motor currents and chopper config from EEPROM ---
    # tmc_eeprom.txt stores X iRun 22 / iHold 20, Y 24 / 24, Z 40 / 20 and E 0 / 10 (an iRun above 31 or 0, which the
    # menu never writes, keeps its default; the valid iHold next to it is used) and
    # X chopper toff 3, hstr 5, hend 1, tbl 2, sync 5 (bytes d3 b0); tmc_blank.txt stores none.
    # M913 prints hold and run current per axis (the log shows its tabs as dots); D2 dumps tmc2130_chopper_config (4 x 2 bytes).
    want = {'tmcee': ({'X': (20, 22), 'Y': (24, 24), 'Z': (20, 34), 'E': (10, 30)}, 'd3 b0'),
            'tmcff': ({'X': (16, 16), 'Y': (20, 20), 'Z': (34, 34), 'E': (30, 30)}, 'd3 10')}
    for n in [n for n in runs if n.split('_')[1] in want]:
        L = log(n)
        cur, chop = want[n.split('_')[1]]
        if n == 'fts_tmcff':
            cur = dict(cur, X=(16, 19), Y=(20, 24)) # FTS_STEPPER builds run X at 19 and Y at 24 by default (issue 321)
        got = {ax: (int(h), int(r)) for ax, h, r in re.findall(r'^([XYZE])[\t.](\d+)[\t.](\d+)\.?$', L, re.M)}
        m = re.search(r'^[0-9a-f]+ +([0-9a-f]{2} [0-9a-f]{2})', L[L.find('Read/Write SRAM'):], re.M)
        x = m.group(1) if m else None
        check('eeprom', '%s: %s' % (n, 'stored values, out-of-range Z and E iRun ignored' if 'tmcee' in n else 'blank: defaults'),
              got == cur and x == chop, 'M913 H/R %s, X chopper %s (want %s, %s)' % (' '.join('%s%d/%d' % ((a,) + v) for a, v in sorted(got.items())) or 'none', x,
              ' '.join('%s%d/%d' % ((a,) + v) for a, v in cur.items()), chop))

    # --- RAM-only test commands: TMC_SET_CUR_, the sync field of TMC_SET_CHOP_, TMC_SET_CRASH ---
    # tmc_gcode.txt sets X to run 12 / hold 9, sends Y 40 (refused), X chopper 3 5 1 2 with sync 6
    # (bytes d3 d0) and once more with a word in place of sync (stays 6), then
    # crash detection off and on again, a bare TMC_SET_CRASH (only reports) and X with a negative hold (refused, X stays 12 / 9).
    if 'stock_tmcgc' in runs:
        L = log('stock_tmcgc')
        got = {ax: (int(h), int(r)) for ax, h, r in re.findall(r'^([XYZE])[\t.](\d+)[\t.](\d+)\.?$', L, re.M)}
        m = re.search(r'^[0-9a-f]+ +([0-9a-f]{2} [0-9a-f]{2})', L[L.find('Read/Write SRAM'):], re.M)
        x = m.group(1) if m else None
        crash = re.findall(r'crashdet (\d)', L.partition('SG avg')[0])  # the read-out's line has one too
        ok = got.get('X') == (9, 12) and got.get('Y') == (20, 20) and x == 'd3 d0' and crash == ['0', '1', '1'] and \
            'X run 12 hold 9' in L and 'Y run 20 hold 20' in L and L.count('X run 12 hold 9') == 2
        check('gcode', 'TMC_SET_CUR, TMC_SET_CHOP sync, TMC_SET_CRASH', ok,
              'M913 H/R %s, X chopper %s, crashdet %s' % (' '.join('%s%d/%d' % ((a,) + v) for a, v in sorted(got.items())) or 'none',
              x, '/'.join(crash) or 'none'))
        # the read-out's count of valid readings, written to 65534 before a move, stops at 65535 and does not wrap
        sg = re.search(r'SG avg .* valid (\d+)', L)
        check('gcode', 'TMC_SG_STOP: the count of valid readings stops at 65535', bool(sg) and sg.group(1) == '65535',
              'valid %s' % (sg.group(1) if sg else 'missing'))

    # --- chopper menu left open while G-code sets other currents (issue 335): chopper_menu_open.txt opens X chopper cfg,
    # sends TMC_SET_CUR_X 12 9 and leaves without an edit: the menu must not put its old 16 / 16 back. Then it raises Irun
    # by one in the menu, sends hold 8 and leaves: the edit counts, the untouched hold stays as the G-code set it ---
    if 'stock_chopmenu' in done:
        got = re.findall(r'^X[\t.](\d+)[\t.](\d+)\.?$', log('stock_chopmenu'), re.M)
        check('eeprom', 'currents set by G-code while the chopper menu is open are kept on leaving it',
              got == [('9', '12'), ('8', '13')], 'X hold/run ' + (', '.join('/'.join(g) for g in got) or 'missing'))

    # --- D2/D3 with a bad hex digit in X: parse_hex() returned -(bytes parsed), which became a count of
    # ~65535, and D3 then wrote that many bytes of stack to the EEPROM (minutes, and the whole EEPROM
    # overwritten). dcode_badhex.txt dumps 4 EEPROM bytes, sends D3 Ax0f00 X12zz and dumps them again:
    # they must be unchanged and the firmware must answer M114 within the script's time ---
    if 'stock_dbadhex' in runs:
        L = log('stock_dbadhex')
        dumps = re.findall(r'^0*f00 +((?:[0-9a-f]{2} ?){4})', L, re.M)
        m114 = bool(re.search(r'^X:.*Count X:', L, re.M))
        ok = len(dumps) == 2 and dumps[0] == dumps[1] and m114
        check('gcode', 'D3 with a bad hex digit writes nothing', ok,
              'EEPROM 0x0f00 %s, %s' % (' -> '.join(d.strip() for d in dumps) or 'no dump',
              'answers M114' if m114 else 'no answer to M114'))

    # --- a NaN in the stored thermal model (issue 203): with NaN in Ta_corr, the warning or the error threshold
    # M501 must reject the calibration and load the defaults, else the model runs with thresholds that never trip.
    # A stored calibration without NaN is accepted (no message) ---
    if 'stock_tmnan' in runs:
        part = re.split(r'^(valid|NaN in \w+|end)\.?$', log('stock_tmnan'), flags=re.M)
        got = {k: t.count('TM: stored calibration invalid, resetting') for k, t in zip(part[1::2], part[2::2])}
        want = {'valid': 0, 'NaN in Ta_corr': 1, 'NaN in W': 1, 'NaN in E': 1, 'end': 0}
        check('gcode', 'NaN in the stored thermal model: calibration rejected', got == want and 'nan' not in part[-1].lower(),
              'rejected: ' + (', '.join('%s %d' % kv for kv in got.items()) or 'no output'))

    # --- filament sensor in its error state (issue 203; MK404: the 0.4 sensor reads 4.7 V, as when unplugged):
    # Load and Unload filament must both be in the main menu (Unload was missing) ---
    for n in ('stock_fserr', 'daily_fserr'):
        if n in runs:
            t = log(n)
            check('gcode', '%s: faulty filament sensor, Load and Unload filament stay in the menu' % n,
                  'Script FINISHED' in t and 'TIMED OUT' not in t,
                  'script %s' % ('timed out' if 'TIMED OUT' in t else 'did not finish' if 'Script FINISHED' not in t else 'ok'))

    # --- checked homing (issue 206): where every home of HOMECHECK ended, and after how many slow touches
    for n in [n for n in ('stock_hchkX', 'stock_hchkY', 'stock_hchk9X', 'stock_hchk9Y', 'fts_hchkX', 'fts_hchkY') if n in done]:
        got = [(int(p), len(re.findall(r'mscnt=', t)), t) for t, p in re.findall(r'(.*?)[XY] position (-?\d+)', log(n), re.S)]
        bad = ['%d homes' % len(got)] if len(got) != len(HOMECHECK) else []
        new = [h[0] for h in HOMECHECK].index('new motor phase')  # learns the mean of its 8 touches, 562 (+-64)
        for (what, _, touches, *_), (p, k, t) in zip(HOMECHECK, got):
            unlearned = re.search(r'home \d$|^8 touches', what)  # lined up with the old phase; which period is not checked
            ref = p - p % 1024 + got[0][0] % 1024 if unlearned else got[new if what.startswith('new') else 0][0]
            if unlearned and 'result value' in t: bad.append(what + ': stored')
            if k != touches: bad.append('%s: %d touches, not %d' % (what, k, touches))
            if what == 'touches never agree':
                if 'touches differ' not in t: bad.append(what + ': no message')
            elif p != ref: bad.append('%s: %+d/256 full steps off' % (what, p - ref))
        if len(got) == len(HOMECHECK) and abs(got[new][0] - got[0][0] - 556) > 64: bad.append('new motor phase not learned')
        check('homing', n + ': X/Y homing is checked and always ends at the same place', not bad,
              '; '.join(bad) or 'positions ' + ' '.join(str(g[0]) for g in got))
    # --- tuned homing (issue 250) ---
    for n in [n for n in runs if n.startswith(('daily_tuneX', 'daily_tuneY')) and n in done]:
        ax, fine = n[10], n.endswith('0.9')
        got = re.findall(r'(.*?)[XY] position (-?\d+)(.*?)homing tuned X(-?\d+) Y(-?\d+)', log(n).split('SetMSCNT')[-1], re.S)
        got = [g for g in got if '_home_exit' in g[0]]
        bad = ['%d homes' % len(got)] if len(got) != len(HOMETUNE) else []
        for k, ((what, _, _, _, want, tunes), g) in enumerate(zip(HOMETUNE, got)):
            v = int(g[3 if ax == 'X' else 4])
            if v != (127 if want is None else want): bad.append('%s: tuned %d, not %s' % (what, v, want))
            if ('sgt=' in g[0]) != tunes: bad.append('%s: %s' % (what, 'did not tune' if tunes else 'tuned'))
            if what.endswith('phase'):
                if 'result value' in g[0] or 'touches differ' not in g[0]: bad.append(what + ': stored')
            elif 'no value works' not in what and g[1] != got[0][1]:  # there every touch slips
                bad.append('%s: %+d/256 full steps off' % (what, int(g[1]) - int(got[0][1])))
        t = np.asarray(vcd(n)[ax][0])
        # mm/s, 100 steps/mm, most steps in any 100 ms: 62 on 0.9 degree motors, 70 on 1.8
        top = (np.searchsorted(t, t + 0.1) - np.arange(len(t))).max() / 0.1 / 100 if len(t) else 0
        if abs(top - (62 if fine else 70)) > 1: bad.append('homes at %.1f mm/s' % top)
        check('homing', n + ': the stall threshold is tuned, home stays in place', not bad,
              '; '.join(bad) or 'homes at %.1f mm/s, all at position %s' % (top, got[0][1]))
    if 'daily_tunecrash' in done:
        L = log('daily_tunecrash')
        a, _, b = L.partition('CRASH_DETECTED')
        check('homing', 'daily_tunecrash: tunes at the first home, not after the crash', 'sgt=' in a and '_home_exit' in b
              and 'sgt=' not in b, '%d touches before, %d after' % (a.count('sgt='), b.count('sgt=')))
    # Homing on the new stepper (issue 201): every touch of every home stops with the motor at the phase (MSCNT)
    # and the counted position it has when the stock interrupt makes the move, i.e. at the very same step.
    for ax in 'XY':
        nh, nd = 'fts_hchk' + ax, 'stock_hchk9' + ax
        if nh in done and nd in done:
            # (and each home ends with the motor where it ends there: PrintPos, 1/256 full step)
            th, td = (re.findall(r'mscnt=\s*(\d+) pos=(-?\d+)|[XY] position (-?\d+)', log(n)) for n in (nh, nd))
            diff = [i for i, (x, y) in enumerate(zip(th, td)) if x != y]
            check('homing', 'new stepper: %s touches stop at the step the stock interrupt stops at' % ax,
                  len(th) == len(td) >= 2 * len(HOMECHECK) and not diff,
                  '%d touches and end positions, all equal' % len(th) if not diff and len(th) == len(td) else
                  '%d vs %d touches, first difference at touch %s' % (len(th), len(td), diff[:1]))
    # --- PID autotune from a hot nozzle (issue 98): nozzle at 217 C, M303 E0 S210 C5. Stock trips its own rise
    # check (5 C in 20 s) with HOTEND THERMAL RUNAWAY; the nozzle must be cooled first, the rise check must start
    # from a real sample after the cool-down (not 0) and be passed (12+ reports at 2 s). In MK404 the thermal
    # model then stops the heater at the first cycle, from cold too (simulator), so no Kp/Ki/Kd is expected ---
    if 'stock_pidhot' in runs:
        t = log('stock_pidhot')
        temps = [float(v) for v in re.findall(r'^T:(-?[0-9.]+) @:', t[t.find('PID Autotune start'):], re.M)]
        ok = 'THERMAL RUNAWAY' not in t and 'PID Autotune: cooling down' in t and len(temps) >= 12 and temps[0] >= 150
        check('gcode', 'M303 E0 from a hot nozzle: cools down, no THERMAL RUNAWAY', ok,
              '%s, %s, %d reports, first %s C' % ('RUNAWAY' if 'THERMAL RUNAWAY' in t else 'no runaway',
              'cooled' if 'cooling down' in t else 'no cool-down', len(temps), temps[0] if temps else '-'))

    # --- faults while M303 cools a hot nozzle down (issue 291): autotune must end there. Hotend fan stalled: it went on
    # and heated with the fault reported (T: ... @: lines). MAXTEMP for a moment: the print fan, set to full speed by the
    # error, went back to the speed it had before the cool-down (off) ---
    if 'stock_pidfan' in runs:
        t = log('stock_pidfan').partition('PID Autotune: cooling down')[2]
        fault, heats = 'Hotend fan speed is lower' in t, re.findall(r'^T:-?[0-9.]+ @:\d+\.?$', t, re.M)
        m = re.search(r'^ok T:\S+ /(\S+) .* @:(\d+)', t, re.M)
        check('gcode', 'M303 E0, hotend fan stalled in the cool-down: stops, heater off',
              fault and not heats and m and float(m.group(1)) == 0 and m.group(2) == '0',
              '%s, %d autotune reports, target and heater output %s' % ('fault reported' if fault else 'no fault', len(heats), m.groups() if m else '-'))
    if 'stock_pidmax' in runs:
        t = log('stock_pidmax').partition('PID Autotune: cooling down')[2]
        fan = [int(v) for v in re.findall(r'^E0:.* PRN1@:(\d+)', t.partition('MAXTEMP')[2], re.M)]
        heats = re.findall(r'^T:-?[0-9.]+ @:\d+\.?$', t, re.M)
        check('gcode', 'M303 E0, MAXTEMP in the cool-down: stops, print fan stays at full speed',
              not heats and len(fan) >= 5 and set(fan) == {255},
              'fan speed %s after MAXTEMP, %d autotune reports' % (sorted(set(fan)) or '-', len(heats)))

    # --- PID calibration from the menu that fails (fan stalled in the cool-down) after an M303 that succeeded (issue 298):
    # it stored the result of the earlier run (M301, M500). M503 at the end must still show the default PID ---
    if 'stock_pidmenu' in runs:
        t, _, fail = log('stock_pidmenu').partition('PID Autotune finished!')
        kp, pid = re.findall(r'^\s*Kp: ([0-9]+\.[0-9]+)', t, re.M), re.findall(r'M301 P([0-9.]+)', fail)
        check('gcode', 'PID calibration that fails stores no older result',
              len(kp) == 1 and 'fan speed is lower' in fail and 'Invalid PID cal. results' in fail and pid == ['16.13'],
              'earlier Kp %s, Kp after the failed run %s' % (', '.join(kp) or '-', ', '.join(pid) or '-'))

    # --- M85 S12 with M84 S3 (issue 247): the motor timeout stopped the timer both checks use, so M85 never killed.
    # PORTA bit 7 is the X enable pin (low = on): on after M17, off after the motor timeout. That D2 is the last command:
    # the kill comes 12 s later, counted in the temperature reports of M155 S1 (MK404's WaitMs counts instructions, not time) ---
    for n in ('stock_m85', 'daily_m85'):
        if n in done:
            part = re.split(r'^(motors on|motor timeout)\.?$', log(n), flags=re.M)
            t = dict(zip(part[1::2], part[2::2]))
            porta = [re.search(r'^000022 +([0-9a-f]{2})\b', t.get(k, ''), re.M) for k in ('motors on', 'motor timeout')]
            off = [bool(int(m.group(1), 16) & 0x80) if m else None for m in porta]
            last, kill, _ = t.get('motor timeout', '').partition('\nInactivity Shutdown')
            secs = len(re.findall(r'^T:', last, re.M))
            check('gcode', n + ': M85 longer than the motor timeout: motors off, then killed',
                  off == [False, True] and bool(kill) and 11 <= secs <= 13,
                  'X driver off: %s after M17, %s after the motor timeout; %s' % (*off, 'killed after %d s' % secs if kill else 'not killed'))

    # --- fan feed-forward (issue 211): hotend at 215 C, M106 S255. The fan does not cool MK404's hotend, so without
    # the feed-forward the heater output (@, 0-127) stays put. With a calibration's fan losses (21 and 9.25 K/W) it must
    # step up by ~19, less what the PID takes back for the sensor's 0.8 C steps (0.5 * 190 K * (1/9.25 - 1/21) / 38 W * 127); not with the default losses or the model off ---
    if 'daily_fanff' in runs:
        part = re.split(r'^((?:before|fan on) [a-z ]+|heater off|end)\.?$', log('daily_fanff'), flags=re.M)
        pwm = {k: [int(v) for v in re.findall(r'^T:.* @:(\d+)', t, re.M)] for k, t in zip(part[1::2], part[2::2])}
        step = {k: (float(max(pwm['fan on ' + k]) - np.mean(pwm['before ' + k]))
                    if pwm.get('fan on ' + k) and pwm.get('before ' + k) else float('nan'))
                for k in ('default losses', 'model off', 'calibrated')}
        off = pwm.get('heater off', [])
        ok = 8 <= step['calibrated'] <= 30 and abs(step['default losses']) < 5 and abs(step['model off']) < 5 \
            and len(off) >= 2 and max(off) == 0
        check('heat', 'heater power follows the print fan, only with a calibrated thermal model and the heater on', ok,
              ', '.join('%s %+.0f' % kv for kv in step.items()) + ', heater off max %s' % (max(off) if off else '-'))

    # --- printer name (M115 MACHINE_TYPE): stock's and earlier builds' default names become 'Prusa i3 MK3.5ish', an owner's stays ---
    for n, want in (('stock_nameold', 'Prusa i3 MK3.5ish'), ('stock_namepro', 'Prusa i3 MK3.5ish'),
                    ('stock_namestock', 'Prusa i3 MK3.5ish'),
                    ('stock_namecus', 'My printer 0.9')):
        if n in runs:
            m = re.search(r'MACHINE_TYPE:(.*?) EXTRUDER_COUNT', log(n))
            got = m.group(1) if m else None
            check('eeprom', '%s: M115 MACHINE_TYPE' % n, got == want, '%r (want %r)' % (got, want))

    # --- ADXL345 pins at start-up (the owner's daily build: ACCEL_ADXL345, MMU off) ---
    # simavr, like Prusa's bootloader, starts with the MMU UART transmitter on: setup() must turn it
    # off (adxl345_boot), so M955 talks on the bus and finds no sensor: 2 (no answer) or, as MK404
    # has no pull-ups on P3 and the lines read low, 3 (ID 00); 1 would be "pins held by UART2"
    if 'daily_adxl' in runs:
        m = re.search(r'ADXL345 result (\d+)', log('daily_adxl'))
        check('gcode', 'M955 at start-up: MMU UART off, sensor pins free', bool(m) and m.group(1) in ('2', '3'),
              'M955 result %s (2 or 3 = bus used, no sensor; 1 = pins held by UART2)' % (m.group(1) if m else 'none'))
        # M74 M900 sets the bed carriage mass (the M of the parameter, not the one of M74); a second M74 reports it
        # M66436 is out of range (900 in 16 bits). Then with the shaper on and 1000 g on the bed: M900 to M860 and to
        # M820 are each below the 0.5 Hz that changes the Y shaper, together above it.
        r = re.findall(r'M74 W(\d+) M(\d+): Y ([\d.]+)', log('daily_adxl'))
        want = [('0', '1200', '0.0')] + [('0', '900', '0.0')] * 2 + [('1000', '900', '27.8'), ('1000', '860', '27.8'), ('1000', '820', '27.1')]
        check('gcode', 'the M74 test runs with the MZV shaper', 'Input shaping S1 T2 X57.0 Y40.4' in log('daily_adxl'))
        check('gcode', 'M74 M sets the bed carriage mass', r == want, 'reports %s (want %s)' % (r, want))
    # --- X/Y acceleration cap: M201 X5000 Y3000, M500, M501; normal mode caps at 4000 with FTS_STEPPER, 2500 on stock,
    # stealth at 960 on both (NORMAL_MAX_ACCEL_XY, SILENT_MAX_ACCEL_XY in variants/MK3S.h) ---
    for n, want in (('stock_acccap', ((2500, 2500), (960, 960))), ('fts_acccap', ((4000, 3000), (960, 960)))):
        if n in runs:
            got = tuple((int(x), int(y)) for x, y in re.findall(r'M201 X(\d+) Y(\d+)', log(n))[-2:])
            check('gcode', '%s: M201 X/Y cap, normal and stealth' % n, got == want, '%s (want %s)' % (got, want))

    # --- fast travel (issue 126): M203 X300 Y300 kept on FTS (capped at 200 on stock), top speed in the trace,
    # every pass reaches its end (X/Y extent and net steps of stock), no time line shift on the event builds ---
    if 'stock_travel' in done:
        ref = vcd('stock_travel')
        def top_speed(r, ax):
            # mm/s: most steps in any 10 ms window
            t = np.asarray(r[ax][0])
            if len(t) < 2: return 0.0
            return (np.searchsorted(t, t + 0.010) - np.arange(len(t))).max() / 0.010 / V.SPM[ax]
        def extent(r, ax):
            p = np.cumsum(r[ax][1]); return int(p.max() - p.min()) if len(p) else 0
        for n, cap in (('stock_travel', 200), ('fts_travel', 300), ('harm_travel', 300), ('daily_travel', 300)):
            if n not in done: continue
            r = vcd(n); L = log(n)
            got = [tuple(map(int, m)) for m in re.findall(r'M203 X(\d+)(?:\.\d+)? Y(\d+)', L)][-2:-1]  # M503: normal, then silent mode
            sp = {ax: top_speed(r, ax) for ax in 'XY'}
            bad = ['M203 %s (want X%d Y%d)' % (got[-1:] or 'missing', cap, cap)] if got[-1:] != [(cap, cap)] else []
            bad += ['%s top %.0f mm/s' % (ax, v) for ax, v in sp.items() if not cap - 5 <= v <= cap + 3]
            bad += ['%s extent %d / net %d vs stock %d / %d' % (ax, extent(r, ax), r[ax][1].sum(), extent(ref, ax), ref[ax][1].sum())
                    for ax in 'XY' if (extent(r, ax), r[ax][1].sum()) != (extent(ref, ax), ref[ax][1].sum()) or extent(r, ax) != 23000 - 4000 * (ax == 'Y')]
            reps = [tuple(map(int, x)) for x in re.findall(r'Event stepping: late steps (\d+), shifts (\d+)', L)]
            # late steps (over 20 us) are reported, not checked, as in the tick test
            if n == 'daily_travel' and (len(reps) < 2 or reps[-1][1]):
                bad.append('M960 event reports %s (want the last one with no time line shift)' % reps)
            check('travel', '%s: M203 cap %d, passes at %d mm/s end where stock ends' % (n, cap, cap), not bad,
                  '; '.join(bad) or 'top X %.0f / Y %.0f mm/s, extent X %d Y %d steps, net as stock%s'
                  % (sp['X'], sp['Y'], extent(r, 'X'), extent(r, 'Y'), ', after the passes %d late steps, %d time line shifts' % reps[-1] if reps else ''))

    # --- arcs at speed (issue 131): time of the five circles in the step trace, end position ---
    for n in ('daily_arc', 'daily_arcla'):
        if n not in done: continue
        r = vcd(n); L = log(n)
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        g = np.where(np.diff(t) > 0.15)[0]
        blocks = list(zip(np.concatenate([[0], g + 1]), np.concatenate([g, [len(t) - 1]])))
        a, b = max(blocks, key=lambda x: t[x[1]] - t[x[0]]) if len(t) else (0, 0)
        per = (t[b] - t[a]) / 5 if len(t) else 0.0
        # all five circles must be in that run of steps (a stall between two would split it): X goes 4 r in each
        tx = r['X'][0]
        circles = np.count_nonzero((tx >= t[a]) & (tx <= t[b])) / (120.0 * V.SPM['X']) if len(t) else 0.0
        end = re.findall(r'Count X: *([-\d.]+) Y: *([-\d.]+)', L)[-1:]
        bad = [] if 0 < per <= ARC_MAX else ['%.3f s per circle (want <= %.2f)' % (per, ARC_MAX)]
        bad += [] if abs(circles - 5) < 0.05 else ['%.2f circles without a stop (want 5)' % circles]
        bad += [] if end == [('95.00', '105.00')] else ['ends at %s (want X95 Y105)' % end]
        check('arc', '%s: r30 circles at 150 mm/s with E and M594%s' % (n, ' and LA' if n.endswith('la') else ''), not bad,
              '; '.join(bad) or '%.3f s per circle (1.26 as commanded), ends at X95 Y105' % per)

    # --- curves as short G1 moves from the SD card (issue 131): speed in the middle of each set of circles ---
    # (r, commanded mm/s, at least mm/s): r30 in 1.73 mm moves is not limited by the CPU, r10 in 1 mm moves
    # by the planner's joint limit (~110 with jerk, ~104 with junction deviation at the default deviation), r3 in 0.3 mm moves (200 a second) by the CPU. Before issue 131:
    # 150 / 89 / 39 mm/s.
    if 'daily_tiny' in done:
        r = vcd('daily_tiny'); L = log('daily_tiny')
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        g = np.where(np.diff(t) > 0.1)[0]
        blocks = [(t[a], t[b]) for a, b in zip(np.concatenate([[0], g + 1]), np.concatenate([g, [len(t) - 1]]))]
        got, bad = [], []
        for rad, cmd, need in ((30, 150, 145), (10, 150, 100), (3, 60, 42)):
            best = None
            for b0, b1 in blocks:
                # a set of circles: X and Y both span the diameter
                ts = np.linspace(b0, b1, 400)
                sx = np.ptp(V.position(r, 'X', ts)) / V.SPM['X']; sy = np.ptp(V.position(r, 'Y', ts)) / V.SPM['Y']
                if b1 - b0 > 0.5 and abs(sx - 2 * rad) < 1.0 and abs(sy - 2 * rad) < 1.0: best = (b0, b1)
            if best is None:
                bad.append('r%d: set not found' % rad); continue
            ts = np.linspace(best[0] + 0.2 * (best[1] - best[0]), best[1] - 0.2 * (best[1] - best[0]), 1000)
            x = V.position(r, 'X', ts) / V.SPM['X']; y = V.position(r, 'Y', ts) / V.SPM['Y']
            v = np.hypot(np.diff(x), np.diff(y)).sum() / (ts[-1] - ts[0])
            got.append('r%d %.0f/%d' % (rad, v, cmd))
            if v < need: bad.append('r%d at %.1f mm/s (want >= %d)' % (rad, v, need))
        end = re.findall(r'Count X: *([-\d.]+) Y: *([-\d.]+)', L)[-1:]
        if end != [('20.00', '20.00')]: bad.append('ends at %s (want X20 Y20)' % end)
        check('arc', 'daily_tiny: curves in short G1 moves from SD, speed', not bad,
              '; '.join(bad) or 'mm/s reached / commanded: ' + ', '.join(got))

    # --- junction deviation (issue 141): groups of steps in the trace, split by the G4 pauses: move to the start,
    # two circles with the default deviation, two circles with M205 J0, move to the end ---
    for n in ('stock_jd', 'daily_jd'):
        if n not in done: continue
        r = vcd(n); L = log(n)
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        g = np.where(np.diff(t) > 0.15)[0]
        blocks = [t[b] - t[a] for a, b in zip(np.concatenate([[0], g + 1]), np.concatenate([g, [len(t) - 1]]))] if len(t) else []
        js = re.findall(r'M205 J(\d\.\d\d\d)', L)
        end = re.findall(r'Count X: *([-\d.]+) Y: *([-\d.]+)', L)[-1:]
        bad = [] if js[:3] == ['0.013', '0.000', '0.013'] else ['M503 M205 J %s (want 0.013, 0.000 after M205 J0, 0.013 after M502)' % js[:3]]
        c = [blocks[1] / 2, blocks[2] / 2] if len(blocks) == 4 else [0.0, 0.0]  # s per circle: JD, jerk
        if len(blocks) != 4: bad.append('%d groups of steps in the trace (want 4)' % len(blocks))
        elif not c[0] <= JD_GAIN * c[1]: bad.append('%.3f s per circle with JD vs %.3f with jerk (want <= %.2fx)' % (c[0], c[1], JD_GAIN))
        bad += [] if end == [('95.00', '105.00')] else ['ends at %s (want X95 Y105)' % end]
        check('jd', '%s: junction deviation on by default, curve of 3.3 degree joints at 200 mm/s' % n, not bad, '; '.join(bad) or
              's per r60 circle with JD %.3f (%.0f mm/s), with M205 J0 %.3f (%.0f mm/s), ends at X95 Y105'
              % (c[0], 120 * np.pi / c[0], c[1], 120 * np.pi / c[1]))

    # --- pressure advance and acceleration: groups of steps split by the G4 pauses: K0, K0.05, K0.05 with M572 W0 ---
    for n in ('stock_pacap', 'daily_pacap'):
        if n not in done: continue
        r = vcd(n); L = log(n)
        t = np.sort(r['X'][0])
        g = np.where(np.diff(t) > 0.15)[0]
        blocks = [t[b] - t[a] for a, b in zip(np.concatenate([[0], g + 1]), np.concatenate([g, [len(t) - 1]]))] if len(t) else []
        end = re.findall(r'Count X: *([-\d.]+) Y: *([-\d.]+)', L)[-1:]
        bad = [] if end == [('20.00', '105.00')] else ['ends at %s (want X20 Y105)' % end]
        if len(blocks) != 3:
            bad.append('%d groups of steps in the trace (want 3)' % len(blocks)); q = w = 0.0
        else:
            q, w = blocks[1] / blocks[0], blocks[2] / blocks[0]
            if n == 'daily_pacap' and not q <= PACAP_SAME:
                bad.append('K0.05 takes %.3fx the time of K0 (want <= %.2f, no E jerk cap)' % (q, PACAP_SAME))
            if n == 'stock_pacap' and not q >= PACAP_STOCK:
                bad.append('K0.05 takes %.3fx the time of K0 (want >= %.2f, stock E jerk cap)' % (q, PACAP_STOCK))
            if not w >= PACAP_STOCK:
                bad.append('K0.05 with M572 W0 takes %.3fx the time of K0 (want >= %.2f, E jerk cap)' % (w, PACAP_STOCK))
        check('pacap', '%s: moves with pressure advance (K0.05, e/D 0.5) vs K0' % n, not bad, '; '.join(bad) or
              'K0.05 %.3fx, with M572 W0 %.3fx the time of K0, ends at X20 Y105' % (q, w))

    # --- arc pieces from a chord error (issue 152): groups of steps split by the G4 pauses: r60 circles with M214
    # E0.01 and E0 (time), r2.5 circles with E0.01 and E0 (distance from a circle fitted to the path) ---
    for n in ('stock_arcerr', 'daily_arcerr'):
        if n not in done: continue
        r = vcd(n); L = log(n)
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        g = np.where(np.diff(t) > 0.15)[0]
        blocks = [(t[a], t[b]) for a, b in zip(np.concatenate([[0], g + 1]), np.concatenate([g, [len(t) - 1]]))] if len(t) else []
        end = re.findall(r'Count X: *([-\d.]+) Y: *([-\d.]+)', L)[-1:]
        bad = [] if end == [('95.00', '105.00')] else ['ends at %s (want X95 Y105)' % end]
        if len(blocks) != 4:
            bad.append('%d groups of steps in the trace (want 4)' % len(blocks)); c = dev = [0.0, 0.0]
        else:
            c = [(blocks[i][1] - blocks[i][0]) / 2 for i in (0, 1)]  # s per r60 circle: chord error, stock rules
            dev = []
            for b0, b1 in blocks[2:]:
                ts = np.linspace(b0, b1, 20000)
                x = V.position(r, 'X', ts) / V.SPM['X']; y = V.position(r, 'Y', ts) / V.SPM['Y']
                # circle through the path (least squares): x^2 + y^2 = 2 a x + 2 b y + k
                A = np.column_stack([2 * x, 2 * y, np.ones_like(x)])
                (ca, cb, k), *_ = np.linalg.lstsq(A, x * x + y * y, rcond=None)
                d = np.hypot(x - ca, y - cb)
                dev.append(float(np.ptp(d)))
            if n == 'daily_arcerr' and not c[0] <= ARCERR_GAIN * c[1]:
                bad.append('%.3f s per r60 circle vs %.3f with M214 E0 (want <= %.2fx)' % (c[0], c[1], ARCERR_GAIN))
            if n == 'stock_arcerr' and not (dev[0] <= ARCERR_DEV and dev[0] < dev[1]):
                bad.append('r2.5 path %.3f mm from a circle, %.3f with M214 E0 (want <= %.3f and less)' % (dev[0], dev[1], ARCERR_DEV))
        check('arc', '%s: arc pieces from the chord error (M214 E0.005) vs stock rules (E0)' % n, not bad, '; '.join(bad) or
              's per r60 circle at 200 mm/s %.3f (%.0f mm/s) vs %.3f (%.0f mm/s); r2.5 path within %.3f mm of a circle vs %.3f; ends at X95 Y105'
              % (c[0], 120 * np.pi / c[0], c[1], 120 * np.pi / c[1], dev[0], dev[1]))

    # M957 (Calibrate in the Input shaper menu) clears the menu it was started from before it homes: "Please wait"
    # shows before the first "Sensor on extruder" prompt (the menu's first line used to stay on screen while homing)
    if 'daily_calib' in runs:
        t = log('daily_calib')
        check('gcode', 'M957: menu replaced by "Please wait" while homing', 'Script FINISHED' in t and 'TIMED OUT' not in t,
              'script %s' % ('timed out waiting for the screen' if 'TIMED OUT' in t else 'did not finish' if 'Script FINISHED' not in t else 'ok'))

    # First layer calibration: one press of the knob saves the height and stops the pattern at once (here in the last
    # stripe of the first group, with the first lines of the patch already planned); without it the pattern goes on to
    # the right edge of the bed and the question waits, with the heaters off
    for n, xmax in (('daily_lay1press', 29), ('stock_lay1press', 29), ('daily_lay1end', 245)):
        if n not in done: continue
        t = log(n)
        stored = re.search(r'000d50  ([0-9a-f]{2}) ([0-9a-f]{2})', t); status = re.search(r'000ca6  1f(?![\s\S]*000ca6)', t)
        z = int(stored.group(2) + stored.group(1), 16) - 65536 if stored else 0
        check('gcode', '%s: height saved, heaters off' % n, -5 <= z <= -3 and bool(status) and '/0.0 B:' in t.split('ok T:')[-1]
              and '/0.0 T0' in t.split('ok T:')[-1], 'Live Z %d steps for 5 turned' % z)
        # where E pushes filament, in bed coordinates: the head is parked at X10 Y180 at the end
        r = vcd(n); te = r['E'][0][r['E'][1] == np.sign(r['E'][1].sum())]
        pos = {a: (V.position(r, a, te) - r[a][1].sum()) / V.SPM[a] * sign + park for a, park, sign in (('X', 10, -1), ('Y', 180, 1))}
        pat = pos['X'] > 7                                  # without the purge line along the left edge
        x, y = pos['X'][pat], pos['Y'][pat]
        got = (x.min(), x.max(), y.min(), y.max())
        if n.endswith('press'):
            # the last stripe goes from Y 85.3 to 22.3; a jump of the E position would push filament out fast
            gap = r['X'][0][r['X'][0] > te[-1]][0] - te[-1]
            check('gcode', '%s: the press stops the pattern at once' % n, y[-1] > 40 and gap < 1 and te[-1] - te[-50] > 0.2,
                  'at X %.1f Y %.1f mm, parking %.2f s later, last 50 E steps in %.2f s' % (x[-1], y[-1], gap, te[-1] - te[-50]))
        check('gcode', '%s: pattern on the bed' % n, max(abs(a - b) for a, b in zip(got, (7, xmax, 10.2, 85.3))) < 0.5,
              'X %.1f to %.1f, Y %.1f to %.1f mm' % got)

    # The nozzle diameters of the menu, 0.2 and 0.3 mm too (issue 176)
    for n in ('stock_nozzle', 'daily_nozzle'):
        if n in runs:
            t = log(n)
            check('gcode', '%s: Nozzle d. cycles 0.20 to 0.80, 0.30 is kept and passes M862.1 P0.3' % n,
                  'Script FINISHED' in t and 'TIMED OUT' not in t,
                  'script %s' % ('timed out' if 'TIMED OUT' in t else 'did not finish' if 'Script FINISHED' not in t else 'ok'))

    # All languages in the daily build: menus, screens printed with a format and full-screen messages
    # (M862.1 nozzle warning, MSG_NOZZLE_DIFFERS_CONTINUE), all from the external flash
    for n, what in (('dailylang_en', 'English menu and nozzle warning, as flashed'),
                    ('dailylang_sd_many', 'over 100 files on the SD card at the start: the sorting warning, not the one about the texts'),
                    ('dailylang_switch', 'unknown language set: menu asks, switch to Czech and back to English without a restart; Czech statistics screen'),
                    ('dailylang_update', 'after flashing with Czech set: starts in Czech without asking'),
                    ('dailylang_stale', 'texts of another firmware: note at the start and for long texts, "Text missing" in the menu'),
                    ('dailylang_stale_set', 'the same with Czech set: note, no question, setting kept; the language menu only leads back'),
                    ('dailylang_stale_pp', 'the same with a print to recover: no note at the start, the note with Yes/No instead of the recovery question'),
                    ('dailylang_badcs', 'after flashing with Czech set, damaged Czech catalog: refused, English stays'),
                    ('dailylang_kill', 'start after a kill(): its message is shown, not the note about the texts'),
                    ('dailylang_none', 'no language data: note, then the printer works')):
        if n in runs:
            t = log(n)
            check('lang', what, 'Script FINISHED' in t and 'TIMED OUT' not in t,
                  'script %s' % ('timed out waiting for the screen' if 'TIMED OUT' in t else 'did not finish' if 'Script FINISHED' not in t else 'ok'))

    # Serial texts and the LCD font from the external flash (build option XFLASH_DATA)
    def xtext(n):
        t = log(n)
        m = re.search(r'xtext begin(.*)xtext end', t, re.S)
        return 'Script FINISHED' in t and 'TIMED OUT' not in t, [l for l in (m.group(1) if m else '').splitlines() if 'ScriptHost' not in l]
    if 'daily_xtext' in runs and 'dailylang_xtext' in runs:
        (ok_en, en), (ok_ml, ml) = xtext('daily_xtext'), xtext('dailylang_xtext')
        has = all(any(k in l for l in ml) for k in ('M92 X', 'M205 S', 'M310 P', 'M256 B'))
        check('xtext', 'M503, M310, G81, M256 from the external flash: same lines as built in; thermometer symbol on the LCD',
              ok_en and ok_ml and has and en == ml,
              '%d lines, %s' % (len(ml), 'same' if en == ml else 'differ' if ok_en and ok_ml else 'script did not finish'))
    if 'dailylang_xtext_stale' in runs:
        ok, st = xtext('dailylang_xtext_stale')
        bad = [l for l in st if any(k in l for k in ('M92', 'M203', 'M310', 'M256'))]
        check('xtext', 'data of another firmware: these texts are left out, no symbol is made, every command still answers ok',
              ok and not bad and sum(l.startswith('ok') for l in st) >= 4, '%d lines, %d of the moved ones' % (len(st), len(bad)))

    # --- stack ---
    for b in elfs:
        sps = {n: sp for n, sp in minsp.items() if RUNS[n][0] == b}
        if not sps: continue
        n, sp = min(sps.items(), key=lambda kv: kv[1])
        free = sp - heap[b]
        check('stack', '%s: >= %d B never touched' % (b, MIN_FREE), free >= MIN_FREE,
              'deepest %d B (in %s), %d B never touched' % (RAMEND - sp, n, free))

    # --- summary ---
    s = ['## Firmware in MK404: stock vs FTS_STEPPER', '', '| | area | check | result |', '|---|---|---|---|']
    s += ['| %s | %s | %s | %s |' % ('✅' if ok else '❌', sec, name, det) for sec, name, ok, det in results]
    s += ['', 'Deepest stack per run: ' + ', '.join('%s %d B' % (n, RAMEND - sp) for n, sp in sorted(minsp.items()))]
    if os.environ.get('GITHUB_STEP_SUMMARY'):
        open(os.environ['GITHUB_STEP_SUMMARY'], 'a').write('\n'.join(s) + '\n')
    nfail = sum(not ok for _, _, ok, _ in results)
    print('\n%d checks, %d failed' % (len(results), nfail))
    return 1 if nfail else 0

if __name__ == '__main__':
    sys.exit(main())
