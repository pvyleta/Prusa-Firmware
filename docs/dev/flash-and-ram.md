# Flash, RAM and CPU: the budget and its rules

The ATmega2560 gives the application 253,952 B of flash (248 KB) and 8,192 B of RAM. Current free flash and static
RAM of every build are in the size comment that `.github/workflows/pr-size.yml` posts on each pull request, and the
per-option table in [build-options.md](../build-options.md); this page holds the rules and what things cost.
Numbers are for avr-gcc 15.3 and the date given; measure again before relying on one.

## Rules

- **Static RAM in the daily build (the .bgcode converter).** The converter borrows 4,608 B right below the stack:
  buffers that are idle while it runs are tagged `BG_LEND` (`bglend.h`, section `.noinit`). About 90 B are spare. If
  untagged static RAM grows by more, a conversion stops with "ram short by N B" and the CI run `dailylang_sdbgmenu`
  fails. Fix: tag state that nothing touches during a conversion (motion, menus). No `= {0}` on a tagged variable.
  Tagged buffers aligned to 32 B follow, so 2 B more in `.bss` can take 32 B from the stack (`__heap_start`).
- **LCD texts** are read from the external flash when shown ([ADR 19](decisions/0019-all-texts-live-in-the-external-flash.md)).
  `_T()` is an address in it, not a string: use `_TR()` with `%s` (20 characters), `lcd_printf_T()` for formats,
  `txt_len` / `txt_cpy`; never `strlen_P` or `%S`. Open a text once (`txt_open`, then `txt_read`).
- **A new LCD text** goes into `messages.cpp/.h`, then `lang/update-pot.py` and `update-po.py --all`, and every
  `.po` file is filled in the same pull request. To remove one, delete its entries by hand: the scripts rewrite
  thousands of line-number comments.
- **Diagnostic serial texts** in the external flash (`XFLASH_DATA`) use only `printf_P(XSTR("..."))`, `SERIAL_XPGM`
  and `SERIAL_XLNPGM` (`lang-check-src.py` enforces it), never from an interrupt or a fault path
  ([ADR 26](decisions/0026-safety-and-fault-texts-and-eeprom-defaults-stay-in.md)).
- **EEPROM** only grows (`AGENTS.md`). New items go below the lowest used address and are range checked when read.
- **Stack:** `ci/stack_check.py` allows 300 B per function. Recursion over SD folders (`M20`) and a 675 B frame in
  the PINDA temperature table were real overflows it and the stack analysis found (issues 241, 219).
- **A handler that never returns starts on an empty stack.** The power panic handler does (`PP_EMPTY_STACK()`,
  issue 306): on top of the main loop and of the producer it came in, its 0.3 KB and the 0.25 KB of its moves'
  interrupts did not fit the 1.2 KB at the worst moment.
- **Under 0.1 KB of the stack is spare at the worst moment (12-30, static analysis).** The main loop is 0.36 KB
  deep waiting in a move, 0.6 KB in a tuning home or when a filament runout comes in while a move waits for the
  planner, 0.75 KB if that happens in an arc with a temperature alert drawn at once. The temperature manager, a
  tick with its producer and one short interrupt nest to 0.37 KB on top. New static RAM is paid from the rest.
- **Deepest stack seen in the simulator: 951 B of 1,181 B** (language build, 12-30): the .bgcode converter's file work
  (0.61 KB, of which `bgcode_convert()` is 454 B) under the full nest of 341 B. `sim_tests.py` wants 200 B untouched
  (`MIN_FREE`, 256 B before; the owner agreed on 12-30); issue 316 is to make that frame smaller.
- **The tick of the new stepper must not be held up.** Any interrupt that can run for more than a few tens of
  microseconds is masked while the tick runs (issue 75). A late tick is an audible click.

## What things cost (flash, daily build unless said)

| Item | Flash | Date |
|---|---|---|
| MMU | 19.5 KB | 12-19 |
| Thermal model (kept) | 10.3 KB | 12-18 |
| Tone cancelling (`FTS_HARMONICS`) | 8.3 KB | 12-20 |
| Accelerometer calibration (`ACCEL_ADXL345`) | 7.3 to 8.3 KB | 12-20 |
| XYZ calibration (M45), estimate from symbols | about 18 KB | 12-19 |
| Stock stepper next to the new one | 3.7 KB | 12-24 |
| Self-tuning X/Y homing (`HOMING_AUTOTUNE`) | 2.5 KB | 12-25 |
| Stock Linear Advance in a shaping build | 2.9 KB | 12-23 |
| Farm mode | 2.2 KB | 12-19 |
| Pressure advance on the new stepper | 1.2 KB | 12-19 |
| Junction deviation | 1.2 KB | 12-20 |
| Crash dumps 1.0, D-codes 0.8, MeatPack 0.6, alternative fan 0.5 KB | | 12-24 |

Savings that are in: `FW_SIZE_OPT=1` flags, `-fno-split-wide-types` (2.8 KB), the firmware's own `printf` (1.3 KB),
serial texts and font in the external flash (3.2 KB), all LCD texts there (7.6 KB),
shared thermistor lookup and shorter tables, merged `PSTR` strings, own `parse_long` in place of `strtol`.

The shaped path uses more CPU on average than the stock stepper while printing (a fixed 1 ms producer) but its
peaks are far lower: worst 10 ms window of the stepper about 29 % against 55 to 61 % on a profile print
(MK404, 12-20). The planner keeps up with about 160 moves a second with tone cancelling, E and pressure advance.

Static RAM of the new stepper (12-23): about 1.7 KB more than stock. Its buffers are sized by need; shrinking the
delay lines loses shapers below about 35 to 50 Hz, and shrinking the queues risks late ticks.

## Measuring

`avr-size -A` (.text + .data). For one feature, build with and without its option. For symbols, `avr-nm --size-sort`;
sums over symbols are estimates, because inlined code is counted where it lands. CPU per interrupt and stack depth:
[simulator.md](simulator.md).
