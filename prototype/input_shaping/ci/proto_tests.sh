#!/bin/bash
# Stand-alone tests of the input shaping core (no full firmware, no MK404), a few seconds in all:
#  1. host model: every test path with every shaper must end with exact step counts;
#  2. AVR harness in simavr (MZV, the printer's 57 / 40.4 Hz): same steps in the same order as
#     the host model, no slipped 1 ms ticks; prints the stepper CPU load.
# Needs gcc, avr-gcc, libsimavr-dev, libelf-dev, python3 with numpy.
# Writes a Markdown summary to $GITHUB_STEP_SUMMARY when that is set.
set -u
cd "$(dirname "$0")/.."
PATHS="ring ringxy square circle fast"
fail=0
sum=${GITHUB_STEP_SUMMARY:-/dev/null}
make -s all >/dev/null || { echo "host build failed"; exit 1; }

echo "## Input shaping core (host model and simavr)" >> "$sum"
echo "| path | host: all 7 shapers exact | AVR = host | CPU mean / worst 10 ms | producer max |" >> "$sum"
echo "|---|---|---|---|---|" >> "$sum"
for p in $PATHS; do
  host=ok
  for t in 0 1 2 3 4 5 6; do
    ./out/sim_$p $t 57 $t 40.4 out/${p}_host_$t.csv 2> out/${p}_host_$t.err
    if ! grep -q "step counts exact" out/${p}_host_$t.err; then
      echo "FAIL host $p shaper $t: $(cat out/${p}_host_$t.err | tail -1)"; host=FAIL; fail=1
    fi
  done
  avr_out=$(./run_avr.sh $p 2 57 2 40.4 2>&1)
  echo "== $p"; echo "$avr_out"
  if python3 host/compare_traces.py out/${p}_host_2.csv out/avr_$p.csv; then cmp=ok; else cmp=FAIL; fail=1; fi
  cpu=$(echo "$avr_out" | sed -n 's/.*mean \([0-9.]* %\), worst 10 ms window \([0-9.]* %\).*/\1 \/ \2/p')
  prod=$(echo "$avr_out" | sed -n 's/^TIMER1_COMPB:.*max \([0-9.]* us\).*/\1/p')
  echo "| $p | $host | $cmp | $cpu | $prod |" >> "$sum"
done
# 3. harmonic compensation (build option FTS_HARMONICS): every step in its shifted cell
hc=$(make -s hc_test 2>&1 | tail -1); echo "== harmonic compensation"; echo "$hc"
case "$hc" in *" 0 violations") ;; *) echo "FAIL harmonic compensation"; fail=1;; esac
echo "" >> "$sum"; echo "Harmonic compensation host test: $hc" >> "$sum"
# 4. harmonic compensation with a speed band on X and Y (host/hc_gate_setup.h), MZV: the AVR
#    harness must make the host model's steps without a slipped tick, and the tick boundary
#    (interrupts off) must stay short: it sits between two step events 62.5 us apart.
echo "" >> "$sum"; echo "| path, compensation with speed band | host exact | AVR = host | step event max | tick boundary max, interrupts off |" >> "$sum"
echo "|---|---|---|---|---|" >> "$sum"
for p in circle ringxy fast; do
  make -s out/simhc_$p >/dev/null || { echo "host build failed"; exit 1; }
  host=ok
  ./out/simhc_$p 2 57 2 40.4 out/${p}_hosthc.csv 2> out/${p}_hosthc.err
  grep -q "step counts exact" out/${p}_hosthc.err || { echo "FAIL host $p with speed band"; host=FAIL; fail=1; }
  avr_out=$(AVREXTRA="-DFTS_HARMONICS -DFTS_HC_GATE_TEST" ./run_avr.sh $p 2 57 2 40.4 2>&1)
  echo "== $p, compensation with speed band"; echo "$avr_out"
  if python3 host/compare_traces.py out/${p}_hosthc.csv out/avr_$p.csv; then cmp=ok; else cmp=FAIL; fail=1; fi
  ev=$(echo "$avr_out" | sed -n 's/^TIMER1_COMPA:.*max \([0-9.]*\) us.*/\1/p')
  tb=$(echo "$avr_out" | sed -n 's/.*(tick boundary): mean .* max \([0-9.]*\) us.*/\1/p')
  # limit: 50 us (measured 39 to 47; the default build without the option has 30 to 40)
  python3 -c "import sys; sys.exit(0 if float('${tb:-99}') <= 50 else 1)" || { echo "FAIL tick boundary $tb us"; fail=1; }
  echo "| $p | $host | $cmp | $ev us | $tb us |" >> "$sum"
done
# 5. exact step times for X and Y (build option FTS_FINE): the step time inside a slot within
#    1 us of the exact one (host), and the AVR harness makes the host model's steps at their
#    exact times: same steps and directions, timing error of the single steps within 8 us
#    (measured: 0.7-0.9 us rms, at most about 5.5 us when another interrupt holds one up).
make -s out/fine_test >/dev/null || { echo "host build failed"; exit 1; }
ft=$(./out/fine_test) || { echo "FAIL fine_test (limit 2 counts)"; fail=1; }
echo "== exact step times: $ft"
echo "" >> "$sum"; echo "Exact step times, offset inside a slot: $ft" >> "$sum"
echo "" >> "$sum"; echo "| path, exact step times (MZV) | host exact | AVR = host, timing | stepper CPU load |" >> "$sum"
echo "|---|---|---|---|" >> "$sum"
for p in ring circle fast diag circlefast; do
  make -s out/simfine_$p >/dev/null || { echo "host build failed"; exit 1; }
  host=ok
  ./out/simfine_$p 2 57 2 40.4 out/${p}_hostfine.csv 2> out/${p}_hostfine.err
  grep -q "step counts exact" out/${p}_hostfine.err || { echo "FAIL host $p exact step times"; host=FAIL; fail=1; }
  avr_out=$(AVREXTRA="-DFTS_FINE -Wno-maybe-uninitialized" ./run_avr.sh $p 2 57 2 40.4 2>&1)
  echo "== $p, exact step times"; echo "$avr_out"
  cmp_out=$(python3 host/compare_fine.py out/${p}_hostfine.csv out/avr_$p.csv 8) || { cmp_out="FAIL $cmp_out"; fail=1; }
  echo "$cmp_out"
  echo "$cmp_out" | grep "beyond" | grep -vq " 0.00 % beyond" && { echo "FAIL timing $p"; fail=1; }
  cpu=$(echo "$avr_out" | sed -n 's/^stepper CPU load: \(.*\)/\1/p')
  # limit: 80 % in the worst 10 ms (measured up to 72 %; the plain build stays below 45 %)
  w=$(echo "$avr_out" | sed -n 's/.*worst 10 ms window \([0-9.]*\) %.*/\1/p')
  python3 -c "import sys; sys.exit(0 if float('${w:-999}') <= 80 else 1)" || { echo "FAIL CPU load $w %"; fail=1; }
  echo "| $p | $host | $(echo "$cmp_out" | tr '\n' ' ') | $cpu |" >> "$sum"
done
# 6. pressure advance (M900 K, fts_core.h): every path and shaper exact with K 0.05 and the
#    largest K (1 s); the E lead is K times the averaged E speed; the AVR harness with K 0.05,
#    plain and with exact step times, makes the host model's steps without a slipped tick.
echo "" >> "$sum"; echo "| path, pressure advance K 0.05 (MZV) | host exact | E lead vs K x averaged speed | AVR = host | stepper CPU load |" >> "$sum"
echo "|---|---|---|---|---|"  >> "$sum"
for p in ring ringxy square circle fast; do
  for k in 500 10000; do
    for t in 0 2 6; do
      FTS_PA_K=$k ./out/sim_$p $t 57 $t 40.4 out/${p}_pa.csv 2> out/${p}_pa.err
      grep -q "step counts exact" out/${p}_pa.err || { echo "FAIL host $p pressure advance K $k shaper $t"; fail=1; }
    done
  done
done
# M572 W made wider (5 -> 20 ticks) while flags of advanced E older than the narrow window are still
# in the delay line: the new window must not count them (net E exact, advance back to 0; before the
# fix the advance never returned to 0 and the run did not end)
make -s out/sim_pawiden >/dev/null
for at in 1 30; do
  FTS_PA_K=500 FTS_PA_HALF_AT=5,$at,20 timeout 30 ./out/sim_pawiden 2 57 2 40.4 out/pawiden_$at.csv 2> out/pawiden_$at.err
  grep -q "step counts exact" out/pawiden_$at.err || { echo "FAIL pressure advance, M572 W wider (from tick $at)"; fail=1; }
done
./out/sim_pawiden 2 57 2 40.4 out/pawiden_k0.csv 2>/dev/null
w=$(python3 host/pa_check.py out/pawiden_k0.csv out/pawiden_30.csv 500 20) || { echo "FAIL pressure advance net E, M572 W wider"; fail=1; }
echo "== pawiden, M572 W 0.01 -> 0.04 mid-path: $w"
for p in ringxy square circle; do
  host=ok
  ./out/sim_$p 2 57 2 40.4 out/${p}_host_2.csv 2>/dev/null
  FTS_PA_K=500 ./out/sim_$p 2 57 2 40.4 out/${p}_hostpa.csv 2> out/${p}_hostpa.err
  grep -q "step counts exact" out/${p}_hostpa.err || { echo "FAIL host $p pressure advance"; host=FAIL; fail=1; }
  lead=$(python3 host/pa_check.py out/${p}_host_2.csv out/${p}_hostpa.csv 500) || { echo "FAIL pressure advance net E $p"; fail=1; }
  # the same with the taps fts_init() leaves (no shaper stored): still averaged with the 40 ms triangle
  ./out/sim_$p 0 0 0 0 out/${p}_boot.csv 2>/dev/null
  FTS_BOOT_TAPS=1 FTS_PA_K=500 ./out/sim_$p 0 0 0 0 out/${p}_bootpa.csv 2>/dev/null
  boot=$(python3 host/pa_check.py out/${p}_boot.csv out/${p}_bootpa.csv 500) || { echo "FAIL pressure advance net E $p, boot taps"; fail=1; }
  echo "== $p, pressure advance with the boot taps: $boot"
  bmax=$(echo "$boot" | sed -n 's/.*rms [0-9.]*, max \([0-9.]*\) steps/\1/p')
  python3 -c "import sys; sys.exit(0 if float('${bmax:-99}') <= 4 else 1)" || { echo "FAIL pressure advance lead $p, boot taps"; fail=1; }
  echo "== $p, pressure advance: $lead"
  # limit: 4 steps from K x averaged speed (measured up to 1.25 with the triangle: whole steps)
  dmax=$(echo "$lead" | sed -n 's/.*rms [0-9.]*, max \([0-9.]*\) steps/\1/p')
  python3 -c "import sys; sys.exit(0 if float('${dmax:-99}') <= 4 else 1)" || { echo "FAIL pressure advance lead $p"; fail=1; }
  for opt in "" "-DFTS_FINE -Wno-maybe-uninitialized"; do
    [ -n "$opt" ] && { [ $p = circle ] || continue; make -s out/simfine_$p >/dev/null; FTS_PA_K=500 ./out/simfine_$p 2 57 2 40.4 out/${p}_hostpa.csv 2>/dev/null; }
    avr_out=$(AVREXTRA="-DTEST_PA_K=500 $opt" ./run_avr.sh $p 2 57 2 40.4 2>&1)
    echo "== $p, pressure advance AVR $opt"; echo "$avr_out"
    if [ -n "$opt" ]; then
      cmp_out=$(python3 host/compare_fine.py out/${p}_hostpa.csv out/avr_$p.csv 8) || { cmp_out="FAIL $cmp_out"; fail=1; }
      echo "$cmp_out" | grep "beyond" | grep -vq " 0.00 % beyond" && { echo "FAIL timing $p"; fail=1; }
    else
      cmp_out=$(python3 host/compare_traces.py out/${p}_hostpa.csv out/avr_$p.csv) || { cmp_out="FAIL $cmp_out"; fail=1; }
    fi
    echo "$cmp_out"
    cpu=$(echo "$avr_out" | sed -n 's/^stepper CPU load: \(.*\)/\1/p')
    echo "| $p ${opt:+(exact step times)} | $host | $lead | $(echo "$cmp_out" | tr '\n' ' ') | $cpu |" >> "$sum"
  done
done
rm -f out/avr_ring.elf out/avr_circle.elf out/avr_ringxy.elf out/avr_fast.elf out/avr_diag.elf out/avr_circlefast.elf # built with an option: not for other users

# 7. event-driven stepping (build option FTS_EVENT, Firmware/fts_event_avr.h, the firmware's own
#    code): every step of every axis at its exact time. Same steps and directions as the host
#    model, X / Y timing within 8 us for all but 0.5 % of the steps (measured: 0.15-0.9 us rms,
#    at most 0.08 % beyond 8 us when X and Y fall due together), CPU at most 70 % in the worst
#    10 ms (measured up to 54 %: 200 mm/s on X and Y with fast E), and E alone at the filament
#    unload speed (32.7 kHz, Z / E steps a few at a time).
echo "" >> "$sum"; echo "| path, event-driven stepping (MZV) | host exact | AVR = host, timing | stepper CPU load |" >> "$sum"
echo "|---|---|---|---|" >> "$sum"
for p in ring circle fast diag circlefast diagmax eunload; do
  make -s out/simev_$p >/dev/null || { echo "host build failed"; exit 1; }
  host=ok
  ./out/simev_$p 2 57 2 40.4 out/${p}_hostev.csv 2> out/${p}_hostev.err
  grep -q "step counts exact" out/${p}_hostev.err || { echo "FAIL host $p event steps"; host=FAIL; fail=1; }
  rm -f out/avr_$p.elf
  avr_out=$(EV_REPORT=1 AVREXTRA="-DFTS_EVENT -Wno-maybe-uninitialized" ./run_avr.sh $p 2 57 2 40.4 2>&1)
  echo "== $p, event-driven stepping"; echo "$avr_out"
  # no empty tick while blocks were left, no tick held back, no time line shift, no late step
  echo "$avr_out" | grep -q "^RAM [0-9a-f]*: 00 00 00 00 00 00$" || { echo "FAIL $p event counters (idle, held, shifts, resync shifts, late steps)"; fail=1; }
  # the E fast path never runs while an X / Y step waits (X, E, Y back to back: Y over 20 us late)
  echo "$avr_out" | grep -q "^E steps ahead of a waiting X / Y step: 0$" || { echo "FAIL $p E fast path ahead of a waiting X / Y step"; fail=1; }
  cmp_out=$(python3 host/compare_fine.py out/${p}_hostev.csv out/avr_$p.csv 8) || { cmp_out="FAIL $cmp_out"; fail=1; }
  echo "$cmp_out"
  echo "$cmp_out" | python3 -c "
import sys, re
b = [float(x) for x in re.findall(r'([0-9.]+) % beyond', sys.stdin.read())]
sys.exit(0 if all(x <= 0.5 for x in b) else 1)" || { echo "FAIL timing $p"; fail=1; }
  cpu=$(echo "$avr_out" | sed -n 's/^stepper CPU load: \(.*\)/\1/p')
  w=$(echo "$avr_out" | sed -n 's/.*worst 10 ms window \([0-9.]*\) %.*/\1/p')
  python3 -c "import sys; sys.exit(0 if float('${w:-999}') <= 70 else 1)" || { echo "FAIL CPU load $w %"; fail=1; }
  echo "| $p | $host | $(echo "$cmp_out" | tr '\n' ' ') | $cpu |" >> "$sum"
  rm -f out/avr_$p.elf
done

# 7b. event-driven stepping with pressure advance (M900 K 0.05 and the largest K, 1 s, whose advance
#    is rate limited and still comes out after the delay lines are empty): the E steps of the host
#    model, E as fast-path steps between the tick boundaries (FTS_EVENT_EFAST), none lost at the end.
echo "" >> "$sum"; echo "| path, event stepping + pressure advance (MZV) | host exact | AVR = host, timing | stepper CPU load |" >> "$sum"
echo "|---|---|---|---|" >> "$sum"
for k in 500 10000; do
  for p in circle diag200; do
    make -s out/simev_$p >/dev/null || { echo "host build failed"; exit 1; }
    host=ok
    FTS_PA_K=$k ./out/simev_$p 2 57 2 40.4 out/${p}_hostevpa.csv 2> out/${p}_hostevpa.err
    grep -q "step counts exact" out/${p}_hostevpa.err || { echo "FAIL host $p event steps, pressure advance K $k"; host=FAIL; fail=1; }
    rm -f out/avr_$p.elf
    avr_out=$(EV_REPORT=1 AVREXTRA="-DFTS_EVENT -DTEST_PA_K=$k -Wno-maybe-uninitialized" ./run_avr.sh $p 2 57 2 40.4 2>&1)
    echo "== $p, event-driven stepping, pressure advance K $k"; echo "$avr_out"
    echo "$avr_out" | grep -q "^RAM [0-9a-f]*: 00 00 00 00 00 00$" || { echo "FAIL $p event counters, pressure advance K $k"; fail=1; }
    # the E fast path never runs while an X / Y step waits (X, E, Y back to back: Y over 20 us late)
    echo "$avr_out" | grep -q "^E steps ahead of a waiting X / Y step: 0$" || { echo "FAIL $p E fast path ahead of a waiting X / Y step"; fail=1; }
    cmp_out=$(python3 host/compare_fine.py out/${p}_hostevpa.csv out/avr_$p.csv 8) || { cmp_out="FAIL $cmp_out"; fail=1; }
    echo "$cmp_out"
    echo "$cmp_out" | python3 -c "
import sys, re
b = [float(x) for x in re.findall(r'([0-9.]+) % beyond', sys.stdin.read())]
sys.exit(0 if all(x <= 0.5 for x in b) else 1)" || { echo "FAIL timing $p pressure advance K $k"; fail=1; }
    cpu=$(echo "$avr_out" | sed -n 's/^stepper CPU load: \(.*\)/\1/p')
    echo "| $p, K $k | $host | $(echo "$cmp_out" | tr '\n' ' ') | $cpu |" >> "$sum"
    rm -f out/avr_$p.elf
  done
done

# 8. event-driven stepping with the harmonic compensation (FTS_EVENT + FTS_HARMONICS): the host test
#    puts every step where the ideal position crosses its shifted cell boundary (random speeds,
#    reversals, gain changes); the AVR harness makes the host model's steps at their times, with the
#    speed band of hc_gate_setup.h and with the table on at every speed (FTS_HC_ALWAYS), also at
#    200 mm/s on X and Y with fast E (diagmax), the worst case for the CPU.
evhc=$(make -s evhc_test 2>&1 | tail -1); echo "== event stepping with harmonic compensation"; echo "$evhc"
case "$evhc" in *" 0 violations") ;; *) echo "FAIL event stepping with harmonic compensation"; fail=1;; esac
echo "" >> "$sum"; echo "Event stepping with harmonic compensation, host test: $evhc" >> "$sum"
echo "" >> "$sum"; echo "| path, event stepping + compensation (MZV) | host exact | AVR = host, timing | stepper CPU load |" >> "$sum"
echo "|---|---|---|---|" >> "$sum"
for opt in "" "-DFTS_HC_ALWAYS"; do
  for p in circle diag diagmax; do
    rm -f out/simevhc_$p; make -s out/simevhc_$p HOSTEXTRA="$opt" >/dev/null || { echo "host build failed"; exit 1; }
    host=ok
    ./out/simevhc_$p 2 57 2 40.4 out/${p}_hostevhc.csv 2> out/${p}_hostevhc.err
    grep -q "step counts exact" out/${p}_hostevhc.err || { echo "FAIL host $p event + compensation $opt"; host=FAIL; fail=1; }
    rm -f out/avr_$p.elf
    avr_out=$(EV_REPORT=1 AVREXTRA="-DFTS_EVENT -DFTS_HARMONICS -DFTS_HC_GATE_TEST $opt -Wno-maybe-uninitialized" ./run_avr.sh $p 2 57 2 40.4 2>&1)
    echo "== $p, event stepping + compensation $opt"; echo "$avr_out"
    echo "$avr_out" | grep -q "^RAM [0-9a-f]*: 00 00 00 00 00 00$" || { echo "FAIL $p event counters $opt"; fail=1; }
    # the E fast path never runs while an X / Y step waits (X, E, Y back to back: Y over 20 us late)
    echo "$avr_out" | grep -q "^E steps ahead of a waiting X / Y step: 0$" || { echo "FAIL $p E fast path ahead of a waiting X / Y step"; fail=1; }
    cmp_out=$(python3 host/compare_fine.py out/${p}_hostevhc.csv out/avr_$p.csv 8) || { cmp_out="FAIL $cmp_out"; fail=1; }
    echo "$cmp_out"
    echo "$cmp_out" | python3 -c "
import sys, re
b = [float(x) for x in re.findall(r'([0-9.]+) % beyond', sys.stdin.read())]
sys.exit(0 if all(x <= 0.5 for x in b) else 1)" || { echo "FAIL timing $p $opt"; fail=1; }
    cpu=$(echo "$avr_out" | sed -n 's/^stepper CPU load: \(.*\)/\1/p')
    w=$(echo "$avr_out" | sed -n 's/.*worst 10 ms window \([0-9.]*\) %.*/\1/p')
    # limit 75 %: with the table on at every speed 200 mm/s on X and Y with fast E (diagmax) takes 71 %
    # (3.3 us more per shifted step), a 220 mm/s diagonal 60 %
    python3 -c "import sys; sys.exit(0 if float('${w:-999}') <= 75 else 1)" || { echo "FAIL CPU load $w %"; fail=1; }
    echo "| $p ${opt:+(at every speed)} | $host | $(echo "$cmp_out" | tr '\n' ' ') | $cpu |" >> "$sum"
    rm -f out/avr_$p.elf
  done
done

# 9. crash detection between ticks: the step interrupts latch the TMC2130 stall outputs, as the
#    tick looks at them only once per ms. simrun (FTS_STALL, avr/simrun.c stall_poll) pulls PK2 (X)
#    and PK7 (Y) low for 100 us, at every phase of the tick: every pulse during which its axis
#    stepped must set its bit in the latch, and no bit may be set without a pulse. Plain, exact
#    step times (latch in the DDA event) and event stepping (latch in the X / Y step interrupts).
echo "" >> "$sum"; echo "| path, 100 us stall pulses | plain | exact step times | event stepping |" >> "$sum"
echo "|---|---|---|---|" >> "$sum"
for p in circle fast; do
  row="| $p |"
  for opt in "" "-DFTS_FINE -Wno-maybe-uninitialized" "-DFTS_EVENT -Wno-maybe-uninitialized"; do
    rm -f out/avr_$p.elf
    st=$(STALL=1 AVREXTRA="$opt" ./run_avr.sh $p 2 57 2 40.4 2>&1 | grep "^stall pulses")
    echo "== $p, stall pulses $opt: ${st:-none}"
    echo "$st" | python3 -c "
import sys, re
m = re.search(r'X caught (\d+) of (\d+), Y caught (\d+) of (\d+) .*spurious (\d+)', sys.stdin.read())
ok = m and m.group(1) == m.group(2) and m.group(3) == m.group(4) and int(m.group(2)) >= 100 and int(m.group(4)) >= 100 and m.group(5) == '0'
sys.exit(0 if ok else 1)" || { echo "FAIL stall latch $p $opt"; fail=1; }
    row="$row $(echo "$st" | sed -n 's/.*: \(X caught .*\)/\1/p') |"
    rm -f out/avr_$p.elf
  done
  echo "$row" >> "$sum"
done

# 10. thermistor lookup (Firmware/temptable.h, not input shaping, but the same simavr setup): the
#     tables with only their raw column give the old pair lookup's float, bit for bit, for every
#     16-bit raw value (prototype/temptable/run.sh).
tt=$(../temptable/run.sh 2>&1) || fail=1
echo "== thermistor lookup"; echo "$tt"
echo "" >> "$sum"; echo "Thermistor lookup: $(echo "$tt" | tail -1)" >> "$sum"

# 11. bed PWM interrupt (Firmware/heatbed_pwm.cpp, not input shaping either): for every duty the heater
#     pin is high as long as with the interrupt before its jump table was replaced, and it makes no
#     more sub-8-cycle pulses (prototype/heatbed/run.sh).
hb=$(../heatbed/run.sh 2>&1) || fail=1
echo "== bed PWM"; echo "$hb"
echo "" >> "$sum"; echo "Bed PWM: $(echo "$hb" | tail -1)" >> "$sum"

# 12. ADXL345 accelerometer driver (Firmware/adxl345.c, build option ACCEL_ADXL345, issue #88): the
#     software I2C against a simulated sensor: configuration, 200 samples, no device, wrong device,
#     a bus stuck mid-read, the MMU UART on; the AVR never drives SDA/SCL high (prototype/adxl345/run.sh).
ax=$(../adxl345/run.sh 2>&1) || fail=1
ax=$(echo "$ax" | grep -v Loaded)
echo "== ADXL345 driver"; echo "$ax"
echo "" >> "$sum"; echo "ADXL345 driver: $(echo "$ax" | tail -2 | tr '\n' ' ')" >> "$sum"

# 13. resonance test (build options ACCEL_ADXL345 + FTS_STEPPER, issue #88): the sine excitation in
#     the generator ends exactly where it started and the firmware's model of the whole-step
#     staircase is within 5 % of the amplitude made (host/exc_test.c); the sweep (Firmware/resonance.cpp) against a simulated
#     resonator, sensor clock off by 0.8 %, gravity, noise: every point within 3 % or one sensor
#     count; the MZV frequency (Firmware/res_fit.c) on six simulated responses scores within 10 %
#     of Klipper's own fit (computed in double), and a sensor that stops sampling ends the sweep
#     with the axis at rest (prototype/adxl345/host/res_run.sh); a Y shaper
#     change while printing (M74) waits for Y to pause, with no pause as long as it takes, and has
#     no effect on the motion, where a plain tap swap loses steps (host/swap_test.c);
#     the end of a move with FTS_HOMING is waited for up to the longest tap only, and nothing left in the
#     delay lines comes out with a later, longer shaper (host/drain_test.c); on the AVR
#     (simavr) a pending change costs the producer at most 10 us a tick more and exc_tick() at most
#     25 us, with FTS_HOMING too, where making the change at a start from rest adds at most 150 us (avr/bench_exc.c).
ex=$(make -s exc_test 2>&1) || fail=1
ex=$(echo "$ex" | tail -1)
sw=$(make -s swap_test 2>&1) || fail=1
sw=$(echo "$sw" | grep -E "^(change|plain|quick|live|FAIL)")
dr=$(make -s drain_test 2>&1) || fail=1
bx=$(make -s bench_exc 2>&1) || fail=1
bh=$(make -s bench_exch 2>&1) || fail=1
bx=$(echo "$bx"; echo "with FTS_HOMING:"; echo "$bh")
bx=$(echo "$bx" | grep -v Loaded)
rs=$(../adxl345/host/res_run.sh 2>&1) || fail=1
rs=$(echo "$rs" | grep -E '^(sweep|sensor stops|resonance sweep|shaper choice|FAIL)')
echo "== resonance test"; echo "$ex"; echo "$rs"; echo "$sw"; echo "$dr"; echo "$bx"
echo "" >> "$sum"; echo "Resonance excitation: $ex" >> "$sum"; echo "" >> "$sum"; echo "Resonance sweep: $(echo "$rs" | tr '\n' ' ')" >> "$sum"; echo "" >> "$sum"; echo "Live shaper change: $(echo "$sw" | tr '\n' ' ')" >> "$sum"; echo "" >> "$sum"; echo "End of a move with FTS_HOMING: $(echo "$dr" | tail -1)" >> "$sum"; echo "" >> "$sum"; echo "Producer with FTS_EXCITE: $(echo "$bx" | tr '\n' ' ')" >> "$sum"

# 14. planner square root (Firmware/fast_sqrt.c): host model = correctly rounded sqrtf() for every
#    mantissa and exponent parity; the AVR code in simavr = avr-libc's sqrt(), bit for bit.
fs=$(make -s fast_sqrt_test 2>&1) || fail=1
fs=$(echo "$fs" | grep -v Loaded)
echo "== planner square root"; echo "$fs"
echo "$fs" | grep -q "^P$" || { echo "FAIL fast_sqrt"; fail=1; }
echo "" >> "$sum"; echo "Planner square root: $(echo "$fs" | grep -v '^P$' | tr '\n' ' ')" >> "$sum"

# 15. bed calibration fit (Firmware/mesh_bed_calibration.cpp, XYZ calibration): the fit, made
#     smaller, gives the result, skew matrix, offset and stored skew of the fit before, bit for bit,
#     for 24 simulated measurements of the MK3S calibration points (prototype/bedfit/run.sh, ~30 s).
bf=$(../bedfit/run.sh 2>&1) || fail=1
bf=$(echo "$bf" | grep -v Loaded)
echo "== bed calibration fit"; echo "$bf"
echo "" >> "$sum"; echo "Bed calibration fit: $(echo "$bf" | grep '^bed fit:' | head -1)" >> "$sum"

# 16. MMU protocol (Firmware/mmu2_protocol*.cpp) on the PC against a simulated MMU: on a clean line
#     the same requests, states and log as firmware 3.14, on a disturbed line no memory error, a
#     damaged reply isn't taken as "accepted" (prototype/mmu2/run.sh).
mm=$(../mmu2/run.sh 2>&1) || fail=1
echo "== MMU protocol"; echo "$mm"
echo "" >> "$sum"; echo "MMU protocol: $(echo "$mm" | tail -1)" >> "$sum"

# 17. G-code integer parser (Firmware/parse_long.c, in place of the library's strtol()): on the PC the
#     same value and end of number as strtol() for base 10 and 16, fixed and 2 million random texts.
pl=$(../parse_long/run.sh 2>&1) || fail=1
echo "== G-code integer parser"; echo "$pl"
echo "" >> "$sum"; echo "G-code integer parser: $(echo "$pl" | tail -1)" >> "$sum"

# 18. binary G-code converter (Firmware/bgcode.cpp, bgcode_asm.cpp): 300 random .bgcode files with every kind of
#     packed byte, comment, command and reference the converter has a path for: the C++ decoders on the PC and
#     the hand-written AVR loops in simavr give what libbgcode's rules give; the same files with a few bytes
#     changed end with a result, no access outside the RAM (prototype/bgcode/test.sh).
bg=$(../bgcode/test.sh 300 1 2>&1) || fail=1
echo "== binary G-code converter"; echo "$bg"
echo "" >> "$sum"; echo "Binary G-code converter: $(echo "$bg" | tail -1)" >> "$sum"

# 18. small printf (Firmware/printf_small.c, build option PRINTF_SMALL) against avr-libc's float printf in
#     simavr: every conversion the firmware uses. Integers and texts the same; %f at most one unit of the last
#     decimal off, or different only behind the 7th significant digit (prototype/printf_small/run.sh).
ps=$(../printf_small/run.sh 2>&1) || fail=1
ps=$(echo "$ps" | grep -v Loaded)
echo "== small printf"; echo "$ps"
echo "" >> "$sum"; echo "Small printf: $(echo "$ps" | tail -1)" >> "$sum"

[ $fail = 0 ] && echo "proto tests: all passed" || echo "proto tests: FAILED"
exit $fail
