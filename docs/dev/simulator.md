# Working with the simulators

What a session needs to know to run and extend the tests without a printer, beyond
[`prototype/input_shaping/README.md`](../../prototype/input_shaping/README.md) (design, test list, CI). Everything
here was learned the hard way; add to it when a simulator fools you. `ci/` and `mk404/` on this page are in
`prototype/input_shaping/`.

## Setting up

- Firmware: `AGENTS.md` has the build line. Redirect `ninja` output to a file: a failing link prints megabytes of
  DWARF errors. Build a baseline from a `git archive` copy, or uncommitted edits leak into it.
- `ci/proto_tests.sh` needs `libsimavr-dev`. `ci/sim_tests.py` needs numpy and scipy from a venv (the distribution's
  scipy breaks next to pip's numpy 2) and `AVR_PREFIX` pointing at the toolchain's `bin/avr-`.
- MK404: follow the build steps of `.github/workflows/sim-tests.yml` (about 3 minutes); they apply the patches in
  `ci/mk404-*.patch`. The full `sim_tests.py` is about 150 runs and 25 minutes on 4 cores; it needs `MK3S_MULTILANG`
  built for the `dailylang` variant. Do not run two at once: they share `out/`.
- Kill leftover simulators with `pkill -9 -f mk404-bin/MK404` (`pkill -x MK404` matches nothing, and it ignores
  SIGTERM) and remove `/tmp/.X*-lock`. Leftovers slow new runs down.
- The daily English image does not fit 248 KB; CI links it with `-DSIM_ENGLISH_256K=ON`, for the simulator only.
- To measure an image that overflows: after `cmake`, change `__TEXT_REGION_LENGTH__=248K` to `300K` in
  `build.ninja`, then build and run `avr-size`.

## What the simulator gets wrong

- **StallGuard is ideal.** MK404 stalls at once. Real 0.9 degree motors slip two to four electrical periods before
  the driver reports. Never trust the simulator alone for homing or crash detection. `SetRebound`, `AddStop`,
  `SetSlips` in `ci/mk404-mscnt.patch` model a slipping stop.
- **A stall output stays on** for seconds after `X::Stall()` and `X::Reset()`: a stall injected while crash
  detection is off (during a crash recovery) is taken the moment it is back on (`*_crrec`, issue 311).
- **A masked interrupt is lost** without `ci/simavr-masked-irq.patch` (the CI and the build steps above apply it to
  MK404; the AVR harness runs on the distribution's unpatched simavr; sent upstream, fork issue 85): simavr and
  MK404 never run an interrupt whose flag was set while it was masked. The real chip latches it.
  Symptoms: a dropped INT4 (power panic) edge, lost ticks.
- **EEPROM writes take no time** in simavr: the firmware never waits its 3.4 ms a byte. The stock power panic handler
  reports about 150 ms and takes about 1 s with the wait. The external flash does take its (maximum) times.
- **Writing `TIFR1` clears all of its flags**, and `sbi PINx` is done as read-modify-write and toggles other pins.
  Use `ldi` + `out`.
- **`Board::WaitMs` counts instructions, not time**: `WaitMs(7000)` was more than 10 s of firmware time. To time
  something, count `M155 S1` reports.
- **`ScriptHost::SetTimeoutMs` overflows above about 134000**: every line then times out at once. Use 120000. A
  script prints FINISHED even after TIMED OUT.
- **Timing depends on the exact binary**, including the version string from `git describe`. A test that sits near a
  limit can fail for one commit only. To reproduce a CI binary, the clone must describe the same version.
- **The thermal model sits at its trip edge** in heated profile prints (hundreds of "TM: error" lines); warm runs
  set `M310 S0`. Hot start: `Heater_H::SetTemp(220)`, not 215, or `M109 S215` never returns.
- **PID autotune never finishes** in MK404 (the thermal model stops the heater at the first cycle) unless `M310 S0` turns
  the model off (`mk404/tests/pid_menu_fail.txt`). Simulator only.
- **The MMU is firmware 1.0.6** (old protocol): only the error screens can be tested.
- **Motors never lose steps**: they follow any step train. The `motor` check of `sim_tests.py` says where a real
  one could not (`vcd_tool.lag()`); a stop passes only at a stall the driver reports or a power panic (both traced).
- No EEPROM or SD write time, no UART overrun, no CMD18/CMD25 on the SD card.
- With `M350 X8 Y8` on simulated stock motors there are 50 steps/mm, not 100.

## Scripting MK404

- Skip the wizard with the EEPROM pokes in `sim_tests.py`. Wait for "SD card ok" or "SD init fail" before sending
  G-code, and for `ok` after each line: `SendGCode` has no flow control.
- G80 lifts 5 mm per point unless the EEPROM holds a valid skew matrix (the ZCAL pokes in `sim_tests.py`).
- The stepper type and its thresholds load only at boot: after poking them, `Board::Reset()`.
- Knob: the first twist after a change of direction is mostly lost (it depends on the phase to a few ms: when a
  language run picks the wrong row after an unrelated change, change its first wait), twists in menus need about 100 ms between steps, and
  a menu row carries over into the next dialog (a "No" may be preselected).
- `LCD::WaitForText` only sees lines redrawn since the last match: wait on a row right after opening a menu.
- M600 dialogue: "press the knob to unload", press; "successful", press; "Insert filament", wait 2 s, press;
  "Changed correctly", press.
- Power panic: action `Power Panic::Press()`; the SD image must be 64 MB FAT; poke file name, extension and
  directory depth after boot. Time stamps in the trace jump at the reset. `Board::PowerCutUs(n)` right after it cuts
  the power n us later (`ci/mk404-powercut.patch`): the motors settle on a full electrical period; of the page
  the flash is programming, the bytes at odd addresses keep their old values.
  `Board::PowerCutAtEEPROM(address)` cuts when that byte changes.
- SD card: a FAT image named `Prusa_MK3S_SDcard.bin` in the run directory (mtools). Writing needs
  `ci/mk404-sd-write.patch`.
- The run directory keeps `Prusa_MK3S_eeprom.bin`: delete it between manual runs. `G4` sets the status line and
  restarts menu scrolling.
- A language switch needs `--bootloader-file stk500boot_v2_mega2560.hex`.
- A picture of the LCD: run without `-g none` under `xvfb-run -s '-screen 0 1280x1024x24'` and call
  `GLHelper::Snapshot(name)`. `mk404/lcd_shots.py` retakes the menu pictures of the user docs.
- A live script against the simulated printer: start MK404 with `-s` and open the pty of UART0 (the second
  `uart_pty_init` line of the log) with pyserial; the bootloader window is 2 s.

## Measuring

- **Stack:** MK404's `--stack-watch` prints the lowest stack pointer of a run (executed paths only). Without
  `ci/mk404-stack.patch` it also counts half-written stack pointers and reads up to 256 B too deep;
  `ci/stack_check.py` walks the call graph of the whole program (300 B per function plus an allowed list). Indirect
  calls and libc are not followed. The daily build has about 1.3 KB between static RAM and the top of RAM; its
  deepest path under `main` is about 780 B and interrupts can nest about 380 B on top.
- **CPU per interrupt:** the IsrProf patch for MK404 (issue 79) writes, per vector, calls, own cycles, the longest
  call and the worst 10 ms window. It no longer applies cleanly over the CI patches: apply its `Board.cpp` lines by
  hand. Vectors: 17 stock stepper, 18 the tick and producer of the new stepper, 47 temperature manager, 23 bed PWM,
  14 soft PWM, 29 ADC.
- **Before touching the stock stepper interrupt, count the registers its prologue pushes.** One extra loop variable
  cost 73 cycles per call (issue 129); `sim_tests.py` now checks the count.
- A shaped move can drop a +1/-1 step pair: compare net steps, not step counts.
- Pressure advance lead is compared per stretch between pauses, not with one time alignment for the whole run.

## Assembly and link pitfalls

- A C variable read only from assembly needs `__attribute__((used))`, or LTO drops it.
- AVR conditional branches reach 64 words; `sbiw` takes at most 63.
- `PSTR` in a non-static inline function lands in RAM under LTO; `cmake/Check_pstr_ram.cmake` fails the build.
- `-mrelax` can shorten a hand-written `JMP`/`CALL` by a cycle.
- The avr-size "data" column includes `.noinit`: flash is `.text` + `.data` from `avr-size -A`.
