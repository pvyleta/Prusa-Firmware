# 11. Resonance calibration runs on the printer: one ADXL345, software I2C, MZV only

- **Status:** Accepted
- **Date:** 2026-12-19
- **Decided by:** Owner

## Context

The shaper needs a frequency per axis. A USB accelerometer needs a host; the Einsy's serial link is too slow to stream
raw samples. The hardware I2C pins of header P3 sit in the row the filament sensor plug covers.

## Decision

`ACCEL_ADXL345` reads a GY-291 board on the MMU row of P3 with software I2C (address 0x53) and `M957` sweeps an axis,
fits the resonance on the printer and stores an MZV shaper. One sensor is moved from the extruder (X) to the bed (Y).
`M74 W<g>` lowers the Y frequency with the weight of the print; the change is applied only while Y is still.

## Consequences

The MMU and the sensor use the same pins and are never plugged in together. Only MZV is offered (as Prusa's own
firmware defaults to). The Prusa bootloader leaves UART2 on, so the firmware turns it off before using the pins.
