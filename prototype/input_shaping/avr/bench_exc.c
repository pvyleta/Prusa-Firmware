// Cycle counts of the producer (fts_produce) with the FTS_EXCITE additions, on the AVR (simavr):
// the resonance sweep (excitation on, no shaper) and Y moving with a shaper change pending
// (fts_set_taps_live, M74: it waits for Y to stand still) against the same motion without one. Results in bench[] (cycles), read by bench_run.
// Build and run: make bench_exc
#include <avr/io.h>
#include <avr/sleep.h>
#include <avr/interrupt.h>
#include "fts_core.c"
#include "bench_taps.h"

const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { (void)axis; (void)negative; }
void fts_hook_step(uint8_t axis) { (void)axis; }

// 0: sweep (no shaper, excitation), 1: MZV 50/40 with the excitation as motion, 2: the same
// with a change to 35 Hz pending; max and mean cycles of one fts_produce() that made a tick
volatile uint16_t bench[11]; // [6]: fts_set_taps_live, [7]: ticks from the stop to the swap, [8]: exc_tick() max,
// FTS_HOMING: the first tick from rest, [9]: with a change pending (cleared lines, swap), [10]: without

static void measure(uint8_t slot, uint16_t ticks, uint16_t swap_at)
{
    uint32_t sum = 0; uint16_t mx = 0, n = 0;
    for (uint16_t i = 0; i < ticks; ++i) {
        if (i == swap_at) bench[6] = fts_set_taps_live(taps35);
        TCNT1 = 0;
        const uint8_t r = fts_produce();
        const uint16_t c = TCNT1;
        if (r) { if (c > mx) mx = c; sum += c; ++n; }
        fts_tick_boundary();
    }
    bench[slot * 2] = mx; bench[slot * 2 + 1] = n ? (uint16_t)(sum / n) : 0;
}

int main(void)
{
    TCCR1A = 0; TCCR1B = _BV(CS10); // 16 MHz, cycles
    fts_init();
    // sweep at 50 Hz with Klipper's 75 mm/s^2 per Hz, no shaper
    fts_set_taps(taps0);
    fts_excite(1, 50 * 65.536 + 24, 972);
    for (uint8_t i = 0; i < 100; ++i) { fts_produce(); fts_tick_boundary(); } // ramp
    measure(0, 300, 0xFFFF);
    for (uint16_t i = 0; i < 300; ++i) { // exc_tick() alone
        TCNT1 = 0; exc_tick(); const uint16_t c = TCNT1;
        if (c > bench[8]) bench[8] = c;
    }
    fts_flush();
    // the excitation as motion through MZV 50/40, then a live change to 35 Hz
    fts_set_taps(taps40);
    fts_excite(1, 30 * 65.536 + 24, 2000);
    for (uint8_t i = 0; i < 100; ++i) { fts_produce(); fts_tick_boundary(); }
    measure(1, 300, 0xFFFF);
    measure(2, 300, 0);
    // Y stops: the change is made once Y has stood still for the longer shaper
    fts_excite(1, 30 * 65.536 + 24, 0);
    for (uint16_t i = 1; i < 1000 && swap_any; ++i) { fts_produce(); fts_tick_boundary(); bench[7] = i; }
    if (swap_any || memcmp(&taps[1], &taps35[1], sizeof(taps[1]))) bench[7] = 0;
#ifdef FTS_HOMING
    for (uint8_t k = 0; k < 2; ++k) {
        fts_flush();
        fts_set_taps(taps40);
        if (!k) fts_set_taps_live(taps35);
        fts_excite(1, 30 * 65.536 + 24, 2000);
        TCNT1 = 0; fts_produce(); bench[9 + k] = TCNT1;
        if (swap_any) bench[9] = 0xFFFF; // not made at the start from rest
    }
#endif
    cli(); sleep_cpu();
}
