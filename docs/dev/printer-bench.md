# Working on the printer

The printer is the owner's own, an MK3S with 0.9 degree motors on X, Y and E (OMC 17HM15-0904S, 8 microsteps on X/Y,
so 100 steps/mm as in stock) and a stock Z. It is reached over USB from the owner's PC. `AGENTS.md` rule 5 applies:
nothing is flashed unless the owner asks, and a claim says whether it was seen on the printer.

## Before anything moves or heats

- Flashing and tests without motion or heat are one thing; moves, heating, the selftest, M45 and power panic each
  need the owner's word, and moves need a clear bed. Writing the EEPROM needs his word too.
- Do not back up the printer before flashing (neither chip, nor the EEPROM), unless the owner asks for it. After a
  test the test build stays on; the old firmware goes back only on request, from its hex.
- Keep tests short: the few worst cases, not every combination. No sound or motion tests late in the evening.
- Opening the serial port resets the printer; the shown Z is wrong afterwards until homed. One session at a time
  uses the port.
- Test builds need `-DSKIP_LIVE_Z_NOTICE=ON`, or a notice on the display blocks serial until the knob is pressed.

## Flashing both chips

- A MULTILANG hex has two parts, split after the first `:00000001FF` line. First part: `avrdude -c wiring -D`, and
  verify in a separate run (first verifies have failed with read errors; always verify again). Second part (texts,
  external flash): the `xflash_tool.py` used in the tests of issue 199 (`PORT write lang.hex`; `read OUT.bin` reads the
  chip out). It is not in the repository yet. avrdude cannot do it.
- The nozzle must be below 50 C before flashing (the hotend fan stops).
- With pyserial on Windows, never change a port setting while the port is open: the USB chip restarts its UART and
  bytes are lost or made up.
- The USB chip swallows `;` and what follows in uploads; the tool programs such a page twice.
- **An EEPROM read with avrdude from this printer holds half the data, twice** (it reads at doubled addresses). Never
  write one back. When the EEPROM's content is needed, read it with a `D3` dump.

## Running tests

- Run print and high-speed motion tests from the SD card (`M28`/`M29` to write, `M23`/`M24` to run, time from `M118`
  lines). Over USB each line waits for `ok` (about 7 ms), which starves short moves: a G1 circle with E ran 4 to
  16 % slower over USB than from the card.
- Extrusion tests into air: long steps, bed off, no homing, `M0` (knob) before extruding, log temperatures with
  `M155 S1`.
- `M907 <axis><mA>`, `TMC_SET_CUR_`, `TMC_SET_CHOP_`, `TMC_SET_SGT_`, `TMC_SET_WAVE_`, `M924`/`M925` (homing threshold
  and feed rate) and `M350` + `M92` change settings in RAM only. `TMC_SG_START_<axis>` ... `TMC_SG_STOP` prints
  StallGuard statistics.
- Log the serial port before any hands-on step (M45, selftest, power panic); an unlogged M45 cost a repeat.
- A power panic test file must be started from the printer's SD menu: a print started over USB does not store the
  file name the recovery needs. To see how long the power lasts, stream memory dumps from the idle printer and
  count the raw bytes that arrive after the `INT4` line (at 115200 baud 87 us each). Builds with
  `FAST_POWER_PANIC` print no `INT4` line; with `-DTEST_LOG=ON` their next start prints
  `UVLO record: ... power N ms` instead.
- `-DTEST_LOG=ON` also brings back the line for every slow touch of an X/Y home (`step= mscnt= pos=`), which the
  homing scripts read. The daily build prints neither.
- `M960` with no arguments on an event build reports late steps, shifted ticks and the latest tick boundary since
  the last report: the check that the stepper kept up.

## Measuring position

- X: find the right edge of the steel sheet with the PINDA (`M119`, about X 225.9), with all scans at one fixed Z
  (0.02 mm of height moves the edge about 0.1 mm). It repeats within 0.04 mm. Moves of 0.05 mm or less are dropped
  by the firmware, so step more.
- Y has no reachable edge; lost steps on Y were not measured this way. Homing time is useless as a position check
  (it scatters by millimetres).
- Test homing from far (X240) as well as near (X60): a threshold that looked perfect from near failed from far.
- A phase or touch count cannot see a slip of whole electrical periods (0.32 mm on 0.9 degree motors).

## Measuring sound

Judged as heard ([ADR 29](decisions/0029-sound-is-judged-as-people-hear-it.md)). A headset microphone on the PC's
jack works (the built-in microphones are noise-suppressed). Levels compare only within one session and position.
Look at the spectrum of prominent tones with the background removed. Motor tones sit at multiples of the electrical
frequency: axis speed x 3.125 Hz on 0.9 degree motors at 8 microsteps.

## Mechanics that fooled measurements

Loose X pulley set screws (X homing and stall results before 2026-12-19 afternoon are void), the Y belt rubbing its
pulley (a rattle that was not the firmware), an SD card with contact trouble (fails to mount until reseated), and
the floor: resonance calibration is valid only where the printer prints (the owner's stands on a concrete slab on
foam), and a loose PINDA mount: the probe had moved up, triggered late, and the nozzle dragged the paper in M45
(2026-12-25; meshes and Live Z from before that are not comparable with later ones).
