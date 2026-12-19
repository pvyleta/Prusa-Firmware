// Glue between the stock stepper ISR and the harness.
#ifndef STOCK_HARNESS_H
#define STOCK_HARNESS_H
#include "Marlin.h"
#include "planner_types.h"      // generated: block_t and friends, cut from Firmware/planner.h
#include "speed_lookuptable.h"  // the real one from Firmware/
block_t *plan_get_current_block();
void plan_discard_current_block();
#endif
