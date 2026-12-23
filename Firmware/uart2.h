//uart2.h
#ifndef _UART2_H
#define _UART2_H

#include <inttypes.h>

void uart2_init(uint32_t baudRate);
void uart2_putchar(uint8_t c);
int uart2_getchar(); // -1 when nothing has been received

#endif //_UART2_H
