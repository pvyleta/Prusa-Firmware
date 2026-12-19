// Thermistor lookup check (simavr): temptable.h's tt_convert<table>() must give the same float,
// bit for bit, as the pair lookup the firmware used before (copied below) for every 16-bit raw
// value, for the tables the firmware builds use (5 hotend, 1 bed and PINDA, 2000 ambient) and for
// a table that keeps the pair format (247). Prints one line per table and DONE.
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "thermistortables.h"
#include "temptable.h"

// Reference: the pair lookup of Firmware/temperature.cpp before temptable.h (PR 63).
static float __attribute__((noinline)) ref_lookup(const short (*tt)[2], uint8_t len, int raw) {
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
    if (i == len) celsius = PGM_RD_W(tt[i-1][1]);
    return celsius;
}

static int uput(char c, FILE *) { while (!(UCSR0A & (1 << UDRE0))); UDR0 = c; return 0; }
static FILE out;
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static void check(const char *name, const short (*tt)[2], uint8_t len, float (*conv)(int), bool even) {
    uint32_t mism = 0, hash = 0;
    int32_t first = 0;
    for (int32_t r = -32768; r <= 32767; ++r) {
        uint32_t a = bits(ref_lookup(tt, len, (int)r)), b = bits(conv((int)r));
        if (a != b) { if (!mism) first = r; ++mism; }
        hash = hash * 31 + a;
    }
    fprintf_P(&out, PSTR("%s entries %u, raw column only %d: mismatches=%lu (first at raw %ld), hash %08lx\n"),
              name, len, even, mism, first, hash);
}

#define CHECK(T) do { \
    struct L { static float __attribute__((noinline)) f(int r) { return tt_convert<T>(r); } }; \
    check(#T, T, sizeof(T) / sizeof(T[0]), L::f, temptable_is_even(T)); } while (0)

int main() {
    UCSR0B = (1 << TXEN0);
    fdev_setup_stream(&out, uput, NULL, _FDEV_SETUP_WRITE);
#if THERMISTORHEATER_0 == 247
    CHECK(temptable_247);
#else
    CHECK(temptable_5);
    CHECK(temptable_1);
    CHECK(temptable_2000);
#endif
    fprintf_P(&out, PSTR("DONE\n"));
    cli();
    for (;;) asm volatile("sleep"); // simavr stops on sleep with interrupts off
}
