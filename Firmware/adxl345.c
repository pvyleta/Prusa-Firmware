// ADXL345 on software I2C, see adxl345.h.
#include "adxl345.h"
#include <avr/io.h>
#include <util/atomic.h>

#ifdef ACCEL_ADXL345

#define SDA_BIT _BV(0) // PH0 = RX2 = P3 pin 5
#define SCL_BIT _BV(1) // PH1 = TX2 = P3 pin 3

// Registers
#define R_DEVID       0x00
#define R_BW_RATE     0x2C
#define R_POWER_CTL   0x2D
#define R_DATA_FORMAT 0x31
#define R_DATAX0      0x32
#define R_FIFO_CTL    0x38
#define R_FIFO_STATUS 0x39

// Open drain: PORTH bits stay 0, a line is pulled low by making it an output and released by
// making it an input (no internal pull-up). DDRH is not bit-addressable, so each change is a
// read-modify-write with interrupts off (other PORTH/DDRH users: fan, LCD, beeper).
static inline void line_low(uint8_t bit) { ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { DDRH |= bit; } }
static inline void line_release(uint8_t bit) { ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { DDRH &= (uint8_t)~bit; } }

// 40 cycles (2.5 us) per half clock; with the code around it SCL is high and low for at least
// 3.8 us (measured in simavr, prototype/adxl345: ~130 kHz). The high level comes through 4.7 k
// pull-ups to 3.3 V and up to ~1 m of cable (~100 pF): 0.5 us time constant, so 3.8 us leaves
// margin to reach the AVR's input high level. The simavr test fails below 3.0 us.
static inline void half(void) { __builtin_avr_delay_cycles(40); }

static void bus_start(void) {
    line_release(SDA_BIT); line_release(SCL_BIT); half();
    line_low(SDA_BIT); half();
    line_low(SCL_BIT); half();
}

static void bus_stop(void) {
    line_low(SDA_BIT); half();
    line_release(SCL_BIT); half();
    line_release(SDA_BIT); half();
}

// Returns 0 if the device acknowledged.
static uint8_t bus_write(uint8_t b) {
    for (uint8_t i = 0; i < 8; ++i, b <<= 1) {
        if (b & 0x80) line_release(SDA_BIT); else line_low(SDA_BIT);
        half();
        line_release(SCL_BIT); half();
        line_low(SCL_BIT);
    }
    line_release(SDA_BIT); half();
    line_release(SCL_BIT); half();
    const uint8_t nack = PINH & SDA_BIT;
    line_low(SCL_BIT);
    return nack;
}

static uint8_t bus_read(uint8_t ack) {
    uint8_t b = 0;
    line_release(SDA_BIT);
    for (uint8_t i = 0; i < 8; ++i) {
        half();
        line_release(SCL_BIT); half();
        b = (uint8_t)(b << 1) | ((PINH & SDA_BIT) ? 1 : 0);
        line_low(SCL_BIT);
    }
    if (ack) line_low(SDA_BIT);
    half();
    line_release(SCL_BIT); half();
    line_low(SCL_BIT);
    line_release(SDA_BIT);
    return b;
}

static uint8_t write_reg(uint8_t reg, uint8_t val) {
    bus_start();
    uint8_t err = bus_write(ADXL345_ADDR << 1);
    if (!err) err = bus_write(reg);
    if (!err) err = bus_write(val);
    bus_stop();
    return err;
}

// Reads n registers from reg on. Returns 0 on success.
static uint8_t read_regs(uint8_t reg, uint8_t *buf, uint8_t n) {
    bus_start();
    uint8_t err = bus_write(ADXL345_ADDR << 1);
    if (!err) err = bus_write(reg);
    if (!err) {
        bus_start(); // repeated start
        err = bus_write((ADXL345_ADDR << 1) | 1);
    }
    if (!err)
        while (n--) *buf++ = bus_read(n != 0);
    bus_stop();
    return err;
}

static uint8_t pins_free(void) {
#ifdef UCSR2B
    return !(UCSR2B & (_BV(TXEN2) | _BV(RXEN2)));
#else
    return 1;
#endif
}

void adxl345_boot(void) {
#ifdef UCSR2B
    UCSR2B = 0; // the bootloader leaves the MMU UART on: its TX would hold SCL at 5 V
#endif
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { PORTH &= (uint8_t)~(SDA_BIT | SCL_BIT); }
    line_release(SDA_BIT); line_release(SCL_BIT);
}

__attribute__((noinline)) uint8_t adxl345_init(uint8_t rate_code, uint8_t *devid) {
    *devid = 0;
    if (!pins_free()) return ADXL345_BUSY;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { PORTH &= (uint8_t)~(SDA_BIT | SCL_BIT); }
    line_release(SDA_BIT); line_release(SCL_BIT);
    // Free a device stuck in the middle of a read: clock until it lets SDA go, then stop.
    for (uint8_t i = 0; i < 9 && !(PINH & SDA_BIT); ++i) {
        line_low(SCL_BIT); half(); line_release(SCL_BIT); half();
    }
    bus_stop();
    if (read_regs(R_DEVID, devid, 1)) return ADXL345_NO_ACK;
    if (*devid != ADXL345_DEVID_VAL) return ADXL345_BAD_ID;
    if (write_reg(R_POWER_CTL, 0x00)             // standby while configuring
        || write_reg(R_DATA_FORMAT, 0x0B)        // full resolution, +-16 g
        || write_reg(R_BW_RATE, rate_code & 0x0F)
        || write_reg(R_FIFO_CTL, 0x80)           // stream mode
        || write_reg(R_POWER_CTL, 0x08))         // measure
        return ADXL345_NO_ACK;
    return ADXL345_OK;
}

__attribute__((noinline)) void adxl345_stop(void) {
    if (pins_free()) write_reg(R_POWER_CTL, 0x00);
    line_release(SDA_BIT); line_release(SCL_BIT);
}

__attribute__((noinline)) uint8_t adxl345_read_xyz(int16_t xyz[3]) {
    uint8_t b[6];
    if (read_regs(R_DATAX0, b, 6)) return 1;
    for (uint8_t i = 0; i < 3; ++i) xyz[i] = (int16_t)(b[2 * i] | ((uint16_t)b[2 * i + 1] << 8));
    return 0;
}

__attribute__((noinline)) uint8_t adxl345_available(void) {
    uint8_t s;
    if (read_regs(R_FIFO_STATUS, &s, 1)) return ADXL345_BUS_ERROR;
    return s & 0x3F;
}

#endif // ACCEL_ADXL345
