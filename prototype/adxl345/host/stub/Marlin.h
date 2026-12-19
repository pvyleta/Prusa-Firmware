// Stubs for the host test of resonance.cpp (prototype/adxl345/host/res_test.cpp).
#pragma once
#include <stdint.h>
#include <stdbool.h>
#define PSTR(s) (s)
#define X_AXIS 0
#define Y_AXIS 1
unsigned long _millis();
int printf_P(const char *fmt, ...);
void enable_x();
void enable_y();
struct ConfigurationStore { float axis_steps_per_mm[4]; };
extern ConfigurationStore cs;
void fts_shaper_apply();
