// Prints the MZV table of Firmware/res_fit.c (fit_mzv[][]): what an MZV shaper (damping 0.1) made
// for 100 Hz leaves of a vibration at r * 100 Hz, r = 2^((k - 60) / 12), k = 0..96, for the damping
// ratios Klipper tests with (0.075, 0.1, 0.15); 255 = all. Double precision, from Klipper's
// shaper_defs.py. Build: gcc -O2 -o gen_mzv gen_mzv.c -lm
#include <math.h>
#include <stdio.h>
int main(void)
{
    const double z0 = 0.1, df = sqrt(1 - z0 * z0), K = exp(-.75 * z0 * M_PI / df), td = 1 / (100 * df);
    const double a1 = 1 - 1 / sqrt(2.), A[3] = {a1, (sqrt(2.) - 1) * K, a1 * K * K}, T[3] = {0, .375 * td, .75 * td};
    const double s = A[0] + A[1] + A[2], zs[3] = {.075, .1, .15};
    for (int z = 0; z < 3; ++z) {
        printf("    {");
        for (int k = 0; k <= 96; ++k) {
            const double w = 2 * M_PI * 100 * pow(2, (k - 60) / 12.0), d = zs[z] * w, wd = w * sqrt(1 - zs[z] * zs[z]);
            double S = 0, C = 0;
            for (int i = 0; i < 3; ++i) { const double W = A[i] * exp(-d * (T[2] - T[i])); S += W * sin(wd * T[i]); C += W * cos(wd * T[i]); }
            printf("%s%d", k ? (k % 16 ? "," : ",\n     ") : "", (int)lround(fmin(255, 255 * sqrt(S * S + C * C) / s)));
        }
        printf("},\n");
    }
    // smoothing terms (see res_fit.c), dt from the centre of the pulses
    double ts = 0; for (int i = 0; i < 3; ++i) ts += A[i] * T[i] / s;
    double c0 = 0, c1 = 0, c2 = 0;
    for (int i = 0; i < 3; ++i) { const double dt = T[i] - ts, q = A[i] / s * dt * dt; if (dt >= 0) { c0 += A[i] / s * dt; c1 += q; } c2 += q; }
    printf("smoothing c0 %.6e c1 %.6e c2 %.6e\n", sqrt(2.) * 5 * c0, sqrt(2.) * 2500 * c1, 2500 * c2);
    return 0;
}
