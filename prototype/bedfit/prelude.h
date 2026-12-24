// What the bed calibration fit needs from the firmware, for test.cpp (MK3S: HEATBED_V2, Y_MIN_POS -4).
#pragma once
#include <avr/pgmspace.h>
#include <math.h>
#include <stdint.h>
#define HEATBED_V2
#define Y_MIN_POS -4
#define degrees(rad) ((rad) * 57.295779513082320876798154814105)
#define DBG(args...)
#define _n PSTR
#define EEPROM_XYZ_CAL_SKEW 0
enum BedSkewOffsetDetectionResultType : int8_t {
    BED_SKEW_OFFSET_DETECTION_FITTING_FAILED = -2,
    BED_SKEW_OFFSET_DETECTION_PERFECT = 0,
    BED_SKEW_OFFSET_DETECTION_SKEW_MILD = 1,
    BED_SKEW_OFFSET_DETECTION_SKEW_EXTREME = 2
};
extern float stored_skew; // what the fit writes to EEPROM_XYZ_CAL_SKEW
static inline void eeprom_update_float_notify(float *, float value, bool = true) { stored_skew = value; }
static inline void delay_keep_alive(unsigned int) {}
// as hypot_xy() in Firmware/Marlin_main.cpp
static inline float hypot_xy(float x, float y) { return sqrtf(x * x + y * y); }
