#pragma once
#include <stdint.h>
static inline uint8_t _crc8_ccitt_update(uint8_t c,uint8_t d){ d^=c; for(int i=0;i<8;i++) d = d&0x80 ? (d<<1)^7 : d<<1; return d; }
