// Thermistor table lookup (raw ADC value -> degrees C) for temperature.cpp.
//
// The tables in thermistortables.h are {raw, temperature} pairs. Most of the tables in use step the
// temperature by a constant amount from the second entry on (table 1: 300, 295, ... 0; table 2000:
// 125, 120, ... -40; table 5: 713, then 300, 290, ... 0). For those, tt_convert<table>() stores
// only the raw column in flash and works the temperatures out from the first two entries and the
// step, which halves the table. The raw column is copied from the pair table at compile time, so
// the table text stays as it is, and the arithmetic is the same as the pair lookup's, so the result
// is bit-identical for every raw value. A table that is not evenly spaced (e.g. 148, 247) keeps the
// pair format and the pair lookup.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <avr/pgmspace.h>

#define PGM_RD_W(x)   (short)pgm_read_word(&x)

// Piecewise linear lookup in a thermistor table of {raw ADC value, temperature} pairs sorted by
// rising raw value. At or below the first entry it extrapolates from the first two entries; at or
// past the last entry it returns the last temperature.
static inline float __attribute__((noinline)) temptable_lookup(const short (*tt)[2], uint8_t len, int raw) {
    float celsius = 0;
    uint8_t i;

    for (i=1; i<len; i++)
    {
      if (PGM_RD_W(tt[i][0]) > raw)
      {
        celsius = PGM_RD_W(tt[i-1][1]) +
          (raw - PGM_RD_W(tt[i-1][0])) *
          (float)(PGM_RD_W(tt[i][1]) - PGM_RD_W(tt[i-1][1])) /
          (float)(PGM_RD_W(tt[i][0]) - PGM_RD_W(tt[i-1][0]));
        break;
      }
    }

    // Overflow: Set to last value in the table
    if (i == len) celsius = PGM_RD_W(tt[i-1][1]);

    return celsius;
}

// The same lookup for a table that keeps only the raw column (rt). The temperature of entry 0 is
// t_first, of entry 1 t1, and every further entry adds dt. The expression has the same operand
// types as in temptable_lookup (short + int * float / float), so the result is the same float.
static inline float __attribute__((noinline)) temptable_lookup_even(const short *rt, uint8_t len, short t_first, short t1, short dt, int raw) {
    // The raw column never decreases (checked at compile time in tt_convert), so the first entry
    // above raw is found by bisection: 6 reads of a 61-entry table instead of up to 61.
    uint8_t lo = 1, hi = len;
    while (lo < hi) {
        uint8_t mid = (uint8_t)(lo + hi) >> 1;
        if (PGM_RD_W(rt[mid]) > raw) hi = mid;
        else lo = mid + 1;
    }
    // temperature of entry i: t_first for 0, t1 + (i - 1) * dt from 1 on (same short arithmetic as the old loop)
    short t_prev = (lo == 1) ? t_first : (short)(t1 + (short)(lo - 2) * dt);
    if (lo == len)
        return t_prev; // overflow: the last value in the table
    short t = (short)(t1 + (short)(lo - 1) * dt);
    return t_prev +
      (raw - PGM_RD_W(rt[lo-1])) *
      (float)(t - t_prev) /
      (float)(PGM_RD_W(rt[lo]) - PGM_RD_W(rt[lo-1]));
}

template <size_t N> struct temptable_raw_column { short raw[N]; };

template <size_t N> constexpr temptable_raw_column<N> temptable_raw_of(const short (&tt)[N][2]) {
    temptable_raw_column<N> c {};
    for (size_t i = 0; i < N; ++i) c.raw[i] = tt[i][0];
    return c;
}

// True if the temperature steps by the same amount from entry 1 to the last entry.
template <size_t N> constexpr bool temptable_is_even(const short (&tt)[N][2]) {
    if (N < 3) return false;
    for (size_t i = 2; i < N; ++i)
        if (tt[i][1] - tt[i-1][1] != tt[2][1] - tt[1][1]) return false;
    return true;
}

// True if the raw column never decreases (the bisection in temptable_lookup_even needs it).
template <size_t N> constexpr bool temptable_raw_sorted(const short (&tt)[N][2]) {
    for (size_t i = 1; i < N; ++i)
        if (tt[i][0] < tt[i-1][0]) return false;
    return true;
}

// Convert a raw reading with the table TT (a table from thermistortables.h).
template <const auto &TT> static inline __attribute__((always_inline)) float tt_convert(int raw) {
    constexpr uint8_t N = sizeof(TT) / sizeof(TT[0]);
    static_assert(sizeof(TT) / sizeof(TT[0]) < 256, "thermistor table too long");
    if constexpr (temptable_is_even(TT)) {
        static_assert(temptable_raw_sorted(TT), "thermistor table: raw column must not decrease");
        // the bisection adds lo + hi in 8 bits: lo + hi <= 2 * N - 1 must fit
        static_assert(N <= 128, "thermistor table too long for temptable_lookup_even");
        static constexpr temptable_raw_column<N> PROGMEM rt = temptable_raw_of(TT);
        return temptable_lookup_even(rt.raw, N, TT[0][1], TT[1][1], TT[2][1] - TT[1][1], raw);
    } else {
        return temptable_lookup(TT, N, raw);
    }
}
