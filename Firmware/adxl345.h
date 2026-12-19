// ADXL345 accelerometer (e.g. a GY-291 module) on the Einsy P3 header, MMU row (build option
// ACCEL_ADXL345, issue #88). Software I2C, open drain, on the MMU UART pins:
//   P3 pin 1 = 5 V -> VCC, pin 3 = TX2/PH1 -> SCL, pin 5 = RX2/PH0 -> SDA, pin 7 = GND.
// The lines are only ever pulled low or released; the module's own pull-ups (to its 3.3 V
// regulator) make the high level, so the 3.3 V sensor never sees 5 V from the AVR.
// The pins are refused while the MMU UART is enabled: its TX would drive 5 V into the sensor.
#ifndef ADXL345_H
#define ADXL345_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define ADXL345_ADDR      0x53 // SDO low (GY-291 default)
#define ADXL345_DEVID_VAL 0xE5

// Result codes of adxl345_init()
enum {
    ADXL345_OK = 0,
    ADXL345_BUSY,     // the MMU UART owns the pins
    ADXL345_NO_ACK,   // nothing answers at 0x53 (wiring, power, address)
    ADXL345_BAD_ID,   // something answers, but it is not an ADXL345
};

// Call first thing at start-up. The bootloader turns the MMU UART on (UCSR2B RXEN2 | TXEN2) and
// leaves it on, so TX2 drives SCL at 5 V and adxl345_init() would find the pins busy. This turns
// it off and releases both lines; the MMU code turns the UART on again if it starts.
void adxl345_boot(void);

// Takes the pins, checks the device ID and starts measuring: full resolution, +-16 g
// (3.9 mg per count, about 256 counts per g), output data rate `rate_code` (BW_RATE register:
// 0x0A = 100 Hz ... 0x0D = 800 Hz, 0x0E = 1600 Hz, 0x0F = 3200 Hz), FIFO in stream mode
// (it keeps the newest 32 samples).
// *devid gets the ID register (0 if nothing answered).
uint8_t adxl345_init(uint8_t rate_code, uint8_t *devid);

// Puts the sensor into standby and releases the pins.
void adxl345_stop(void);

// Reads one X/Y/Z sample (counts, 3.9 mg each). Returns 0 on success, 1 on a bus error.
uint8_t adxl345_read_xyz(int16_t xyz[3]);

// Number of samples waiting in the FIFO (0..32), ADXL345_BUS_ERROR (0xFF) on a bus error.
#define ADXL345_BUS_ERROR 0xFF
uint8_t adxl345_available(void);

#ifdef __cplusplus
}
#endif
#endif
