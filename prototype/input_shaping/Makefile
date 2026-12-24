# Prototype build: host tests and the AVR harness.
PATHS = ring ringxy square circle fast
# The core lives in the firmware sources; the harnesses build it stand-alone.
FW = ../../Firmware
CFLAGS = -O2 -Wall -Wextra -DFTS_STANDALONE -I$(FW)
all: $(PATHS:%=out/sim_%)
out/blocks_%.h: host/gen_blocks.py
	@mkdir -p out
	python3 host/gen_blocks.py $* $@
out/sim_%: out/blocks_%.h host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c $(FW)/fts_core.h $(FW)/fts_shapers.h
	$(CC) $(CFLAGS) -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c -lm
# host model with the harmonic compensation and a speed band on X and Y (see hc_gate_setup.h)
out/simhc_%: out/blocks_%.h host/sim_main.c host/hc_gate_setup.h $(FW)/fts_core.c $(FW)/fts_shapers.c $(FW)/fts_core.h $(FW)/fts_shapers.h
	$(CC) $(CFLAGS) -DFTS_HARMONICS -DFTS_HC_GATE_TEST -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c -lm
# exact step times for X and Y (FTS_FINE), plain and with the speed band of the compensation
out/simfine_%: out/blocks_%.h host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c $(FW)/fts_core.h $(FW)/fts_shapers.h
	$(CC) $(CFLAGS) -DFTS_FINE -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c -lm
out/simfinehc_%: out/blocks_%.h host/sim_main.c host/hc_gate_setup.h $(FW)/fts_core.c $(FW)/fts_shapers.c $(FW)/fts_core.h $(FW)/fts_shapers.h
	$(CC) $(CFLAGS) -DFTS_FINE -DFTS_HARMONICS -DFTS_HC_GATE_TEST $(HOSTEXTRA) -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c -lm
# event-driven stepping (FTS_EVENT): every step at its exact time, no fixed-rate DDA
out/simev_%: out/blocks_%.h host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c $(FW)/fts_core.h $(FW)/fts_shapers.h
	$(CC) $(CFLAGS) -DFTS_EVENT -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c -lm
out/simevhc_%: out/blocks_%.h host/sim_main.c host/hc_gate_setup.h $(FW)/fts_core.c $(FW)/fts_shapers.c $(FW)/fts_core.h $(FW)/fts_shapers.h
	$(CC) $(CFLAGS) -DFTS_EVENT -DFTS_HARMONICS -DFTS_HC_GATE_TEST $(HOSTEXTRA) -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ host/sim_main.c $(FW)/fts_core.c $(FW)/fts_shapers.c -lm
# FTS_FINE: the step time inside a slot against the exact value, every mag and distance
out/fine_test: host/fine_test.c $(FW)/fts_core.c $(FW)/fts_core.h
	@mkdir -p out
	$(CC) $(CFLAGS) -DFTS_FINE -o $@ host/fine_test.c $(FW)/fts_core.c -lm
# harmonic compensation in the DDA: random speeds and reversals, every step in its cell
out/hc_test: host/hc_test.c $(FW)/fts_core.c $(FW)/fts_core.h
	@mkdir -p out
	$(CC) $(CFLAGS) -DFTS_HARMONICS -o $@ host/hc_test.c -lm
hc_test: out/hc_test
	./out/hc_test
# the same with event-driven stepping: every step at the time the shifted boundary is crossed
out/evhc_test: host/evhc_test.c $(FW)/fts_core.c $(FW)/fts_core.h
	@mkdir -p out
	$(CC) $(CFLAGS) -DFTS_EVENT -DFTS_HARMONICS -o $@ host/evhc_test.c -lm
evhc_test: out/evhc_test
	./out/evhc_test
# resonance test excitation (FTS_EXCITE): a sweep comes back exactly, steps follow the sine
out/exc_test: host/exc_test.c $(FW)/fts_core.c $(FW)/fts_core.h $(FW)/fts_shapers.c
	@mkdir -p out
	$(CC) $(CFLAGS) -DFTS_EXCITE -o $@ host/exc_test.c $(FW)/fts_shapers.c -lm
exc_test: out/exc_test
	./out/exc_test
# shaper change while moving (FTS_EXCITE, M74): no step lost or doubled
out/swap_test: host/swap_test.c $(FW)/fts_core.c $(FW)/fts_core.h $(FW)/fts_shapers.c
	@mkdir -p out
	$(CC) $(CFLAGS) -DFTS_EXCITE -o $@ host/swap_test.c $(FW)/fts_shapers.c -lm
swap_test: out/swap_test
	./out/swap_test
out/drain_test: host/drain_test.c $(FW)/fts_core.c $(FW)/fts_core.h $(FW)/fts_shapers.c
	@mkdir -p out
	$(CC) $(CFLAGS) -DFTS_EXCITE -DFTS_HOMING -o $@ host/drain_test.c $(FW)/fts_shapers.c -lm
drain_test: out/drain_test
	./out/drain_test
# producer cycles on the AVR (simavr) with FTS_EXCITE: sweep, live shaper change, exc_tick()
out/bench_taps.h: out/dump_taps
	./out/dump_taps 0 0 0 0 | sed 's/test_taps/taps0/' > $@
	./out/dump_taps 2 50 2 40 | sed 's/test_taps/taps40/' >> $@
	./out/dump_taps 2 50 2 35 | sed 's/test_taps/taps35/' >> $@
out/bench_exc.elf: avr/bench_exc.c out/bench_taps.h $(FW)/fts_core.c $(FW)/fts_core.h
	avr-gcc -DFTS_STANDALONE -DFTS_EXCITE -I$(FW) -Iout -mmcu=atmega2560 -DF_CPU=16000000UL -Os -std=gnu11 -o $@ avr/bench_exc.c
out/bench_run: avr/bench_run.c
	$(CC) $(CFLAGS) -o $@ avr/bench_run.c -lsimavr -lelf
bench_exc: out/bench_exc.elf out/bench_run
	./out/bench_run out/bench_exc.elf bench
# the same with FTS_HOMING, and a start from rest with a change pending
out/bench_exch.elf: avr/bench_exc.c out/bench_taps.h $(FW)/fts_core.c $(FW)/fts_core.h
	avr-gcc -DFTS_STANDALONE -DFTS_EXCITE -DFTS_HOMING -I$(FW) -Iout -mmcu=atmega2560 -DF_CPU=16000000UL -Os -std=gnu11 -o $@ avr/bench_exc.c
bench_exch: out/bench_exch.elf out/bench_run
	./out/bench_run out/bench_exch.elf bench
# Firmware/fast_sqrt.c: host model against sqrtf(), AVR code in simavr against avr-libc's sqrt()
out/fast_sqrt_model: host/fast_sqrt_model.c $(FW)/fast_sqrt_tab.h
	@mkdir -p out
	$(CC) $(CFLAGS) -o $@ host/fast_sqrt_model.c -lm
out/con_run: avr/con_run.c
	@mkdir -p out
	$(CC) $(CFLAGS) -o $@ avr/con_run.c -lsimavr -lelf
out/fast_sqrt_test.elf: avr/fast_sqrt_test.c $(FW)/fast_sqrt.c $(FW)/fast_sqrt.h $(FW)/fast_sqrt_tab.h
	avr-gcc -mmcu=atmega2560 -Os -Wall -std=gnu11 $(FAST_SQRT_FLAGS) -I$(FW) -o $@ avr/fast_sqrt_test.c $(FW)/fast_sqrt.c -lm
fast_sqrt_test: out/fast_sqrt_model out/con_run out/fast_sqrt_test.elf
	./out/fast_sqrt_model
	./out/con_run out/fast_sqrt_test.elf
clean:
	rm -rf out

# ---- AVR harness (needs avr-gcc and libsimavr) ----
AVRFLAGS = -DFTS_STANDALONE -I$(FW) -mmcu=atmega2560 -DF_CPU=16000000UL -Os -flto -Wall -Wextra -std=gnu11 -ffunction-sections -fdata-sections -Wl,--gc-sections
SHAPER ?= 2 57 2 40.4
out/dump_taps: host/dump_taps.c $(FW)/fts_shapers.c
	$(CC) $(CFLAGS) -o $@ host/dump_taps.c $(FW)/fts_shapers.c -lm
out/simrun: avr/simrun.c
	$(CC) $(CFLAGS) -o $@ avr/simrun.c -lsimavr -lelf
out/avr_%.elf: out/blocks_%.h out/dump_taps avr/main.c $(FW)/fts_core.c $(FW)/fts_core.h
	./out/dump_taps $(SHAPER) > out/taps.h
	avr-gcc $(AVRFLAGS) $(AVREXTRA) -Iout -DBLOCKS_H='"../out/blocks_$*.h"' -o $@ avr/main.c $(FW)/fts_core.c

# ---- stock firmware ISR as a reference, same blocks, same runner ----
FWDIR = ../../Firmware
out/stock_%.elf: out/blocks_%.h avr/stock_ref/main.cpp avr/stock_ref/Marlin.h avr/stock_ref/stock_harness.h avr/stock_ref/make_stock_ref.sh $(FWDIR)/stepper.cpp
	./avr/stock_ref/make_stock_ref.sh $(FWDIR)/stepper.cpp $(FWDIR)/planner.h out
	cp $(FWDIR)/speed_lookuptable.h $(FWDIR)/speed_lookuptable.cpp $(FWDIR)/fts_core.h out/
	avr-g++ -mmcu=atmega2560 -DF_CPU=16000000UL -Os -flto -std=gnu++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics \
	  -ffunction-sections -fdata-sections -Wl,--gc-sections -w \
	  -Iavr/stock_ref -Iout -I. -DBLOCKS_H='"blocks_$*.h"' -o $@ avr/stock_ref/main.cpp out/speed_lookuptable.cpp

report: out/sim_ring
	python3 host/report.py
.PHONY: all clean report hc_test evhc_test exc_test swap_test drain_test bench_exc bench_exch
