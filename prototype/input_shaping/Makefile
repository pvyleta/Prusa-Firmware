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

# ---- stock firmware ISR as a reference, same blocks, same runner ----
FWDIR = ../../Firmware
out/stock_%.elf: out/blocks_%.h avr/stock_ref/main.cpp avr/stock_ref/Marlin.h avr/stock_ref/stock_harness.h avr/stock_ref/make_stock_ref.sh $(FWDIR)/stepper.cpp
	./avr/stock_ref/make_stock_ref.sh $(FWDIR)/stepper.cpp $(FWDIR)/planner.h out
	cp $(FWDIR)/speed_lookuptable.h $(FWDIR)/speed_lookuptable.cpp out/
	avr-g++ -mmcu=atmega2560 -DF_CPU=16000000UL -Os -flto -std=gnu++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics \
	  -ffunction-sections -fdata-sections -Wl,--gc-sections -w \
	  -Iavr/stock_ref -Iout -I. -DBLOCKS_H='"blocks_$*.h"' -o $@ avr/stock_ref/main.cpp out/speed_lookuptable.cpp

report: out/sim_ring
	python3 host/report.py
.PHONY: all clean report
