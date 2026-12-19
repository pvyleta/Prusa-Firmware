// Resonance measurement with the ADXL345 on P3 (build options ACCEL_ADXL345 + FTS_STEPPER,
// issue #88). One axis is shaken with a sine by the time-sliced stepper (fts_excite), one
// frequency at a time; at each frequency the sensor's response at exactly that frequency is
// measured (lock-in: correlation with a sine and a cosine), all three sensor axes together.
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define RES_F_MIN 5    // Hz, as Klipper's TEST_RESONANCES
#define RES_F_MAX 135
#define RES_POINTS (RES_F_MAX - RES_F_MIN + 1)
#define RES_F_OFS 24        // each point is at f + RES_F_OFS / 65.536 Hz (0.366 Hz), see res_sweep()
#define RES_F_OFS_HZ 0.366f

enum {
    RES_OK = 0,
    RES_ERR_SENSOR, // no sensor (see adxl345_init); *detail = its result code
    RES_ERR_MOVE,   // the planner was not empty
    RES_ERR_STOPPED,// the excitation stopped on its own (crash detection, quick stop)
    RES_ERR_DATA,   // the sensor's data did not come in time (FIFO overflow / bus errors)
};

// Sweeps one axis (X_AXIS or Y_AXIS) from RES_F_MIN to RES_F_MAX in 1 Hz steps with Klipper's
// excitation strength accel_per_hz (mm/s^2 per Hz; Klipper's default is 75). The axis must be
// homed and stand where it may move by about 2 / f mm either way (0.4 mm at 5 Hz).
// out[i] (may be NULL): response at RES_F_MIN + i Hz in mm/s^2, scaled to the excitation as
// commanded (the whole steps made differ from the sine, see fts_core.h). Each point is measured
// at 0.37 Hz above the whole Hz (see res_sweep()). echo: print
// every point. Takes about a minute. Returns RES_OK or an error code.
uint8_t res_sweep(uint8_t axis, uint8_t accel_per_hz, uint16_t *out, bool echo, uint8_t *detail);
