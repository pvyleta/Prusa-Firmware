// Minimal stand-in for Firmware/Marlin.h, just enough to compile the unmodified stepper
// interrupt of the stock firmware (cut out of Firmware/stepper.cpp by make_stock_ref.sh)
// in the simavr harness. Pin mapping follows the harness contract of simrun.c.
#ifndef STOCK_REF_MARLIN_H
#define STOCK_REF_MARLIN_H
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define FORCE_INLINE __attribute__((always_inline)) inline
#define NUM_AXIS 4
#define X_AXIS 0
#define Y_AXIS 1
#define Z_AXIS 2
#define E_AXIS 3
#define MAX_STEP_FREQUENCY 40000
#define LIN_ADVANCE
#define BLOCK_BUFFER_SIZE 16
#define min(a, b) ((a) < (b) ? (a) : (b))

// step pins: PORTC0..3, double edge stepping (toggle); direction pins: PORTL0..3
#define STEPBIT_X_AXIS 0
#define STEPBIT_Y_AXIS 1
#define STEPBIT_Z_AXIS 2
#define STEPBIT_E_AXIS 3
#define STEP_NC_HI(axis) (PINC = _BV(STEPBIT_##axis))
#define STEP_NC_LO(axis)
#define X_DIR_PIN 0
#define Y_DIR_PIN 1
#define Z_DIR_PIN 2
#define E0_DIR_PIN 3
#define INVERT_X_DIR 1
#define INVERT_Y_DIR 1
#define INVERT_Z_DIR 1
#define INVERT_E0_DIR 1
#define WRITE_NC(pin, v) do { if (v) PORTL |= _BV(pin); else PORTL &= (uint8_t)~_BV(pin); } while (0)
#define WRITE(pin, v) WRITE_NC(pin, v)

// What the stock ISR polls on every pass: the UART receive flag...
struct MSerialStub {
    static FORCE_INLINE void checkRx() { if (UCSR0A & _BV(RXC0)) { volatile uint8_t c = UDR0; (void)c; } }
};
extern MSerialStub MSerial;
// ...and the crash detection hook (returns at once when crash detection is not armed)
extern volatile uint8_t tmc_stub_silent;
static FORCE_INLINE void tmc2130_st_isr() { if (tmc_stub_silent) return; }
#define TMC2130

#define ENABLE_STEPPER_DRIVER_INTERRUPT()  TIMSK1 |= (1 << OCIE1A)
#define DISABLE_STEPPER_DRIVER_INTERRUPT() TIMSK1 &= ~(1 << OCIE1A)
#endif
