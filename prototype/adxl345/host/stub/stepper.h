#pragma once
#include <stdint.h>
bool st_fts_excite(uint8_t axis, uint16_t dphase, uint16_t amp);
bool st_fts_exciting();
void st_fts_excite_measure(bool on, int32_t lock[2], uint16_t *ticks);
void st_synchronize();
