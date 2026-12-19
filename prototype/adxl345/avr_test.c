// AVR side of the ADXL345 driver test (run with sim_adxl.c in simavr). Calls the real driver
// (Firmware/adxl345.c) and reports each result as a (tag, value) byte pair through GPIOR0;
// GPIOR1 tells the simulated sensor what to do, GPIOR2 = 0xFF ends the run.
#include <avr/io.h>
#include <avr/interrupt.h>
#include "../../Firmware/adxl345.h"

static void report(uint8_t tag, uint8_t v) { GPIOR0 = tag; GPIOR0 = v; }

int main(void) {
    uint8_t id;
    sei(); // the driver must work with interrupts on (it only blocks them for single DDRH changes)
    // 0. start-up as the bootloader leaves it (UART2 receiver and transmitter on, as Prusa's
    //    bootloader does): adxl345_boot() turns the UART off and releases both lines
    UCSR2B = _BV(TXEN2) | _BV(RXEN2);
    adxl345_boot();
    report('O', UCSR2B == 0 && !(DDRH & 3) && !(PORTH & 3));
    // 1. sensor present, but stuck in the middle of a read with SDA low: init must free it
    GPIOR1 = 2;
    report('I', adxl345_init(0x0E, &id));
    report('D', id);
    // 2. 200 samples: the simulated sensor counts up, X = k, Y = -2k, Z = 256 + k
    uint8_t bad = 0;
    for (uint16_t k = 0; k < 200; ++k) {
        int16_t a[3];
        if (adxl345_available() != 5) ++bad;
        if (adxl345_read_xyz(a)) ++bad;
        if (a[0] != (int16_t)k || a[1] != (int16_t)(-2 * (int16_t)k) || a[2] != (int16_t)(256 + k)) ++bad;
    }
    report('S', bad);
    adxl345_stop();
    // 3. nothing connected
    GPIOR1 = 0;
    report('N', adxl345_init(0x0E, &id));
    report('n', id);
    report('A', adxl345_available()); // a bus error, not "nothing waiting"
    // 4. a device that is not an ADXL345
    GPIOR1 = 3;
    report('B', adxl345_init(0x0E, &id));
    report('b', id);
    // 5. MMU UART on: the pins must not be touched
    GPIOR1 = 1;
    UCSR2B = _BV(TXEN2) | _BV(RXEN2);
    const uint8_t ddr = DDRH;
    report('U', adxl345_init(0x0E, &id));
    report('u', DDRH == ddr);
    UCSR2B = 0;
    GPIOR2 = 0xFF;
    for (;;) {}
}
