// Set-up of the speed band test of the harmonic compensation (FTS_HC_GATE_TEST), shared by the
// host model and the AVR harness so that both make the same steps: a 1x + 2x table on X and Y
// (largest shift 88/256 step, largest step of the table 23) that fades in between 600 and 1200
// and is off again from 1700 (1/256 step per tick; the test paths reach about 2050).
// On a diagonal both axes change their gain in the same tick.
#include "fts_core.h"
static const int8_t hc_gate_tab[32] = {59, 75, 85, 88, 83, 70, 52, 31, 8, -13, -31, -44, -50, -51, -47, -39, -30, -21, -15, -12, -13, -17, -24, -31, -37, -41, -39, -32, -20, -2, 18, 39};
static inline void hc_gate_setup(void)
{
    for (uint8_t a = 0; a < FTS_HC_AXES; ++a) {
#ifdef FTS_HC_ALWAYS
        fts_hc_gate(a, 0, 0, 0);    // at every speed
#else
        fts_hc_gate(a, 600, 1200, 1700);
#endif
        fts_hc_set(a, hc_gate_tab);
    }
}
