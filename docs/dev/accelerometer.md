# The accelerometer on the Einsy

How the ADXL345 for resonance calibration (`ACCEL_ADXL345`, `M955`, `M957`) is connected, and why
([ADR 11](decisions/0011-resonance-calibration-runs-on-the-printer-one-adxl345-software.md)). Pin facts are from the
Einsy RAMBo 1.1a schematic (sheet 5) and the MK3S assembly manual; the cable was built and used on the owner's
printer on 2026-12-19.

## Header P3

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | 5 V | 2 | 5 V |
| 3 | TX2 (PH1, 100 R in series) | 4 | GND |
| 5 | RX2 (PH0) | 6 | SCL (PD0) |
| 7 | GND | 8 | SDA (PD1) |
| 9 | PJ5 (MMU reset) | 10 | PK0 (IR filament sensor) |

The IR filament sensor's plug sits on the even pins (the lower row); the odd pins are the MMU's row.

## The cable

A GY-291 board (ADXL345 with its own 3.3 V regulator and pull-ups) on the MMU row, read with software I2C at
about 130 kHz, address 0x53 (SDO low, no wire):

| P3 pin | Signal | GY-291 |
|---|---|---|
| 1 | 5 V | VCC |
| 3 | SCL (PH1) | SCL |
| 5 | SDA (PH0) | SDA |
| 7 | GND | GND |

A plain 1x4 housing on pins 1-3-5-7, about 1 m of cable. The MMU cannot be connected at the same time, and the
firmware must be built with `MMU_SUPPORT=OFF`: the MMU's serial port would drive 5 V onto the clock line.

## Things to know

- The Prusa bootloader leaves UART2 switched on, so at every reset SCL is driven to 5 V for a moment before the
  firmware turns the port off (`adxl345_boot`). A small diode (BAT85 or 1N4148, stripe towards the printer) or 1 k
  in the SCL wire protects the 3.3 V part. A sensor that was wired wrongly at first survived.
- The hardware I2C pins (6 and 8) have no pull-ups on the Einsy and sit under the filament sensor plug. The
  firmware's `twi_init()` drives SCL push-pull at 5 V and enables 5 V pull-ups: never use it with a 3.3 V sensor.
  `swi2c.c` is push-pull too.
- The SPI header is shared with the motor drivers, the SD card and the external flash at 5 V: not for a sensor.
- Serial at 115200 baud carries about 11.5 KB/s and the sensor produces 19.2 KB/s at 3200 Hz, so samples are
  processed on the printer, not streamed.
- X is measured with the sensor on the extruder (the owner's mount is a rigid PETG part screwed in place of the
  filament door), Y with the sensor on the bed. A sensor on the extruder during a Y sweep measures the frame.
- Calibrate where the printer prints; see [printer-results.md](printer-results.md).
