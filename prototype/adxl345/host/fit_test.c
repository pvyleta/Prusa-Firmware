// Host test of the shaper choice (Firmware/res_fit.c) against Klipper's method computed directly
// in double (shaper_calibrate.py: fit_shaper with 0.2 Hz steps, find_best_shaper). For several
// simulated responses the firmware's frequency per shaper type must score within 10 % of
// Klipper's best for that type (scored the exact way), and both axes' pick must agree.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "res_fit.h"
#include "resonance.h"

static const double vtol = 0.05;
static int pulses(int type, double f, double z, double *A, double *T)
{
    const double df = sqrt(1 - z * z), td = 1 / (f * df);
    double K = exp(-z * M_PI / df), K2 = K * K;
    int n = 0;
    switch (type) {
    case 1: A[0] = 1; A[1] = K; n = 2; break;
    case 2: K = exp(-.75 * z * M_PI / df); A[0] = 1 - 1 / sqrt(2.); A[1] = (sqrt(2.) - 1) * K; A[2] = A[0] * K * K; n = 3; break;
    case 3: A[0] = 1; A[1] = 2 * K; A[2] = K2; n = 3; break;
    case 4: A[0] = .25 * (1 + vtol); A[1] = .5 * (1 - vtol) * K; A[2] = A[0] * K2; n = 3; break;
    case 5: { const double V2 = vtol * vtol, X = pow(V2 * (sqrt(1 - V2) + 1), 1. / 3);
              A[0] = (3 * X * X + 2 * X + 3 * V2) / (16 * X); A[1] = (.5 - A[0]) * K; A[2] = A[1] * K; A[3] = A[0] * K2 * K; n = 4; break; }
    case 6: A[0] = .0625 * (1 + 3 * vtol + 2 * sqrt(2 * (vtol + 1) * vtol)); A[1] = .25 * (1 - vtol) * K;
            A[2] = (.5 * (1 + vtol) - 2 * A[0]) * K2; A[3] = A[1] * K2; A[4] = A[0] * K2 * K2; n = 5; break;
    }
    const double step = type == 2 ? .375 : .5;
    for (int i = 0; i < n; ++i) T[i] = step * td * i;
    return n;
}
static double smoothing(int type, double f)
{
    double A[5], T[5]; const int n = pulses(type, f, 0.1, A, T);
    double s = 0, ts = 0; for (int i = 0; i < n; ++i) { s += A[i]; ts += A[i] * T[i]; } ts /= s;
    double o90 = 0, o180 = 0;
    for (int i = 0; i < n; ++i) { if (T[i] >= ts) o90 += A[i] * (5 + 2500 * (T[i] - ts)) * (T[i] - ts); o180 += A[i] * 2500 * (T[i] - ts) * (T[i] - ts); }
    o90 *= sqrt(2.) / s; o180 /= s;
    return o90 > o180 ? o90 : o180;
}
static double vibr(int type, double fs, const double *psd)
{
    double A[5], T[5]; const int n = pulses(type, fs, 0.1, A, T);
    double s = 0; for (int i = 0; i < n; ++i) s += A[i];
    double pmax = 0; for (int i = 0; i < RES_POINTS; ++i) if (psd[i] > pmax) pmax = psd[i];
    const double thr = pmax / 20, zs[3] = {.075, .1, .15};
    double worst = 0;
    for (int z = 0; z < 3; ++z) {
        double rem = 0, all = 0;
        for (int i = 0; i < RES_POINTS; ++i) {
            const double w = 2 * M_PI * (RES_F_MIN + RES_F_OFS_HZ + i), d = zs[z] * w, wd = w * sqrt(1 - zs[z] * zs[z]);
            double S = 0, C = 0;
            for (int j = 0; j < n; ++j) { const double W = A[j] * exp(-d * (T[n - 1] - T[j])); S += W * sin(wd * T[j]); C += W * cos(wd * T[j]); }
            const double v = sqrt(S * S + C * C) / s;
            if (v * psd[i] > thr) rem += v * psd[i] - thr;
            if (psd[i] > thr) all += psd[i] - thr;
        }
        if (rem / all > worst) worst = rem / all;
    }
    return worst;
}
static double score(int type, double f, const double *psd, double *vb, double *sm)
{
    const double b = vibr(type, f, psd), m = smoothing(type, f);
    if (vb) *vb = b;
    if (sm) *sm = m;
    return m * (pow(b, 1.5) + .2 * b + .01);
}
static const int fmin_[7] = {0, 21, 23, 29, 29, 39, 48};
// Klipper's fit_shaper; returns the frequency, *sc its score
static double klipper_fit(int type, const double *psd, double *sc, double *smo)
{
    int nf = 0; double fr[800], vb[800], scs[800], sms[800];
    for (double f = fmin_[type]; f < 150 - 1e-9; f += 0.2) fr[nf++] = f;
    int best = -1;
    for (int k = nf - 1; k >= 0; --k) {
        scs[k] = score(type, fr[k], psd, &vb[k], &sms[k]);
        if (best < 0 || vb[best] > vb[k]) best = k;
    }
    int sel = best;
    for (int k = 0; k < nf; ++k) if (vb[k] < vb[best] * 1.1 + .0005 && scs[k] < scs[sel]) sel = k;
    *sc = scs[sel]; *smo = sms[sel];
    return fr[sel];
}

typedef struct { const char *name; double f1, z1, a1, f2, z2, a2; } resp_t;
static void make(const resp_t *r, double *psd, uint16_t *amp, unsigned seed)
{
    srand(seed);
    double m = 0, x[RES_POINTS];
    for (int i = 0; i < RES_POINTS; ++i) {
        const double f = RES_F_MIN + RES_F_OFS_HZ + i;
        double v = 0;
        const double fs[2] = {r->f1, r->f2}, zs[2] = {r->z1, r->z2}, as[2] = {r->a1, r->a2};
        // belt-driven mass: acceleration made / commanded = 1 / (1 - q^2 + 2 i z q) per mode
        for (int k = 0; k < 2; ++k) if (as[k] > 0) { const double q = f / fs[k]; v += as[k] / sqrt((1 - q * q) * (1 - q * q) + 4 * zs[k] * zs[k] * q * q); }
        v *= 75 * f;
        x[i] = v * (1 + 0.05 * ((rand() % 201) - 100) / 100.0) + 60;
        if (x[i] > m) m = x[i];
    }
    for (int i = 0; i < RES_POINTS; ++i) { amp[i] = (uint16_t)(x[i] * 20000 / m); psd[i] = (double)amp[i] * amp[i]; }
}

int main(void)
{
    static const resp_t R[] = {
        {"X 57 Hz",           57, .08, 1, 0, 0, 0},
        {"Y 40.4 Hz",         40.4, .1, 1, 0, 0, 0},
        {"Y 38 + 62 Hz",      38, .1, 1, 62, .07, .5},
        {"X 85 Hz",           85, .06, 1, 0, 0, 0},
        {"low, damped 30 Hz", 30, .2, 1, 0, 0, 0},
        {"two equal 45 + 70", 45, .08, 1, 70, .08, 1},
    };
    const int nr = sizeof R / sizeof R[0];
    int fail = 0;
    for (int c = 0; c < nr; c += 2) { // pairs: X = R[c], Y = R[c + 1]
        res_fit_t fit[2][FTS_SHAPER_LAST];
        double kfreq[2][7], ksc[2][7], ksm[2][7];
        for (int ax = 0; ax < 2; ++ax) {
            const resp_t *r = &R[c + ax];
            double psd[RES_POINTS]; uint16_t amp[RES_POINTS];
            make(r, psd, amp, 1 + c + ax);
            res_fit(amp, RES_POINTS, fit[ax]);
            printf("%s:\n", r->name);
            for (int t = 1; t <= FTS_SHAPER_LAST; ++t) {
                kfreq[ax][t] = klipper_fit(t, psd, &ksc[ax][t], &ksm[ax][t]);
                double vb, sm;
                const double f = fit[ax][t - 1].freq10 / 10.0, s = score(t, f, psd, &vb, &sm);
                const double rel = s / ksc[ax][t];
                printf("  type %d: firmware %5.1f Hz (vibrations %2u %%, smoothing %.3f) score %.5f; Klipper %5.1f Hz score %.5f vibr %.1f %% -> %+.1f %%\n",
                       t, f, fit[ax][t - 1].vibr, fit[ax][t - 1].smooth, s, kfreq[ax][t], ksc[ax][t], 100 * vibr(t, kfreq[ax][t], psd), 100 * (rel - 1));
                if (rel > 1.10) { printf("FAIL %s type %d: score %.1f %% worse than Klipper's\n", r->name, t, 100 * (rel - 1)); fail = 1; }
                if (fabs(sm / fit[ax][t - 1].smooth - 1) > 0.01) { printf("FAIL smoothing %s type %d\n", r->name, t); fail = 1; }
                if (fabs(vb * 100 - fit[ax][t - 1].vibr) > 2) { printf("FAIL vibrations %s type %d: %.1f vs %u %%\n", r->name, t, vb * 100, fit[ax][t - 1].vibr); fail = 1; }
            }
        }
        // Klipper's pick on the sum of both axes
        int kb = 0; double bs = 0, bm = 0;
        for (int t = 1; t <= FTS_SHAPER_LAST; ++t) {
            const double s = ksc[0][t] + ksc[1][t], m = ksm[0][t] + ksm[1][t];
            if (!kb || s * 1.2 < bs || (s * 1.05 < bs && m * 1.1 < bm)) { kb = t; bs = s; bm = m; }
        }
        const int fb = res_pick(fit[0], fit[1]);
        printf("pick for %s / %s: firmware type %d (X %.1f Hz, Y %.1f Hz), Klipper type %d (X %.1f, Y %.1f)\n", R[c].name, R[c + 1].name,
               fb, fit[0][fb - 1].freq10 / 10.0, fit[1][fb - 1].freq10 / 10.0, kb, kfreq[0][kb], kfreq[1][kb]);
        if (fb != kb) { printf("FAIL pick\n"); fail = 1; }
    }
    printf("shaper choice: %s\n", fail ? "FAILED" : "ok");
    return fail;
}
