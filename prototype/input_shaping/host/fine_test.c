// FTS_FINE: the step time inside a slot without a division (fts_fine_off) against the exact
// value (d / mag of the slot), for every speed below 16 kHz and every distance.
#include <stdio.h>
#include <math.h>
#include "fts_core.h"
const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t a, uint8_t n) { (void)a; (void)n; }

int main(void)
{
    double worst = 0; unsigned wm = 0, wd = 0; unsigned long n = 0; double sum2 = 0;
    for (unsigned m = 1; m < 4096; ++m) {
        uint16_t mul; uint8_t inv;
        fts_fine_scale((uint16_t)m, &mul, &inv);
        for (unsigned d = 1; d <= m; ++d) {
            double exact = (double)d * FTS_FINE_SLOT / m;
            if (exact > FTS_FINE_SLOT - 1) exact = FTS_FINE_SLOT - 1;
            double e = fts_fine_off((uint16_t)d, mul, inv) - exact;
            sum2 += e * e; ++n;
            if (fabs(e) > worst) { worst = fabs(e); wm = m; wd = d; }
        }
    }
    printf("fine step time: worst error %.2f timer counts (%.2f us) at mag %u d %u, rms %.2f counts\n",
           worst, worst / 2, wm, wd, sqrt(sum2 / n));
    return worst <= 2.0 ? 0 : 1;
}
