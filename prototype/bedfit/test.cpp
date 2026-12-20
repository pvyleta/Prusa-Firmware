// Bed calibration fit check (simavr): calculate_machine_skew_and_offset_LS() of the firmware must
// give the same result, matrix, offset and stored skew, bit for bit, as the fit before the flash
// size work (ref_fit.h), for measured points around the MK3S reference points: offsets up to
// +-3 mm, rotation up to +-0.2 degree, skews up to +-1 degree, noise up to +-1.5 mm (so all results, perfect to fitting failed,
// occur). Prints a line per differing case, a summary line and DONE.
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdio.h>
#include <string.h>
#include "prelude.h"

BedSkewOffsetDetectionResultType calculate_machine_skew_and_offset_LS(const float *measured_pts, uint8_t npts,
    const float *true_pts, float *vec_x, float *vec_y, float *cntr, int8_t verbosity_level);
BedSkewOffsetDetectionResultType ref_calculate_machine_skew_and_offset_LS(const float *measured_pts, uint8_t npts,
    const float *true_pts, float *vec_x, float *vec_y, float *cntr, int8_t verbosity_level);

float stored_skew;
// bed_ref_points_4 of MK3S (HEATBED_V2, probe offset 23/5, sheet offset 0/-2)
static const float true_pts[8] PROGMEM = {12.f, 6.f, 220.f, 6.f, 220.f, 198.f, 12.f, 198.f};

static int uput(char c, FILE *) { while (!(UCSR0A & (1 << UDRE0))); UDR0 = c; return 0; }
static FILE out;
static uint32_t rng = 12345;
static float rnd(float a) { // uniform in [-a, a)
    rng = rng * 1103515245UL + 12345UL;
    return a * ((float)(int16_t)(rng >> 16) / 32768.f);
}

struct Res { int8_t r; float v[7]; };
static uint32_t hash;
static bool same(const Res &a, const Res &b) {
    for (uint8_t i = 0; i < 7; ++i) {
        uint32_t x, y; memcpy(&x, &a.v[i], 4); memcpy(&y, &b.v[i], 4);
        if (x != y) return false;
        hash = hash * 31 + x;
    }
    return a.r == b.r;
}

int main() {
    UCSR0B = (1 << TXEN0);
    fdev_setup_stream(&out, uput, NULL, _FDEV_SETUP_WRITE);
    const uint8_t ncase = 24;
    uint8_t mism = 0, counts[5] = {0};
    for (uint8_t k = 0; k < ncase; ++k) {
        // a rotated, shifted and skewed bed with measurement noise
        static const float skew[4] PROGMEM = {0.1f, 0.2f, 0.4f, 1.f}; // degrees
        const float ax = rnd(0.2f) * (float)M_PI / 180.f;
        const float ay = ax + rnd(pgm_read_float(skew + k % 4)) * (float)M_PI / 180.f;
        const float sx = rnd(3.f), sy = rnd(3.f), noise = (k % 3) ? 0.05f : 1.5f;
        float pts[8];
        for (uint8_t i = 0; i < 4; ++i) {
            const float x = pgm_read_float(true_pts + 2 * i), y = pgm_read_float(true_pts + 2 * i + 1);
            pts[2 * i] = cos(ax) * x - sin(ay) * y + sx + rnd(noise);
            pts[2 * i + 1] = sin(ax) * x + cos(ay) * y + sy + rnd(noise);
        }
        Res a, b;
        float *va = a.v, *vb = b.v;
        a.r = calculate_machine_skew_and_offset_LS(pts, 4, true_pts, va, va + 2, va + 4, 0);
        a.v[6] = stored_skew;
        b.r = ref_calculate_machine_skew_and_offset_LS(pts, 4, true_pts, vb, vb + 2, vb + 4, 0);
        b.v[6] = stored_skew;
        if (!same(a, b)) {
            ++mism;
            fprintf_P(&out, PSTR("case %u differs: result %d/%d\n"), k, a.r, b.r);
        }
        ++counts[b.r + 2];
    }
    fprintf_P(&out, PSTR("bed fit: %u cases (failed %u, perfect %u, mild %u, extreme %u): mismatches=%u, hash %08lx\n"),
              ncase, counts[0], counts[2], counts[3], counts[4], mism, hash);
    fprintf_P(&out, PSTR("DONE\n"));
    cli();
    for (;;) asm volatile("sleep"); // simavr stops on sleep with interrupts off
}
