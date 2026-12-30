#pragma once
#include <stdint.h>
// int is 16 bits on the AVR: sums and shifts of the sine wrap here as they do there
struct avr_int {
    int16_t v;
    operator int16_t() const { return v; }
    avr_int operator+(int b) const { return {(int16_t)(v + b)}; }
    avr_int operator>>(int b) const { return {(int16_t)(v >> b)}; }
};
avr_int fts_sine(uint16_t ph);
