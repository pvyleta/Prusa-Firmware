# Prototype build: host tests and the AVR harness.
PATHS = ring ringxy square circle fast
CFLAGS = -O2 -Wall -Wextra
all: $(PATHS:%=out/sim_%)
out/blocks_%.h: host/gen_blocks.py
	@mkdir -p out
	python3 host/gen_blocks.py $* $@
out/sim_%: out/blocks_%.h host/sim_main.c fts_core.c fts_shapers.c fts_core.h fts_shapers.h
	$(CC) $(CFLAGS) -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c fts_core.c fts_shapers.c -lm
clean:
	rm -rf out

# ---- AVR harness (needs avr-gcc and libsimavr) ----
AVRFLAGS = -mmcu=atmega2560 -DF_CPU=16000000UL -Os -flto -Wall -Wextra -std=gnu11 -ffunction-sections -fdata-sections -Wl,--gc-sections
SHAPER ?= 2 57 2 40.4
out/dump_taps: host/dump_taps.c fts_shapers.c
	$(CC) $(CFLAGS) -o $@ host/dump_taps.c fts_shapers.c -lm
out/simrun: avr/simrun.c
	$(CC) $(CFLAGS) -o $@ avr/simrun.c -lsimavr -lelf
out/avr_%.elf: out/blocks_%.h out/dump_taps avr/main.c fts_core.c fts_core.h
	./out/dump_taps $(SHAPER) > out/taps.h
	avr-gcc $(AVRFLAGS) $(AVREXTRA) -Iout -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ avr/main.c fts_core.c
