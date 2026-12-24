/*
  stepper.h - stepper motor driver: executes motion plans of planner.c using the stepper motors
  Part of Grbl

  Copyright (c) 2009-2011 Simen Svale Skogsrud

  Grbl is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  Grbl is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with Grbl.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef stepper_h
#define stepper_h

#include "planner.h"

#ifdef FTS_STEPPER
// Time-sliced stepper with input shaping (fts_core.h). Print moves run on it, homing and
// probing stay on the stock interrupt (with the build option FTS_HOMING they run on it too, and the
// stock interrupt is not built). Timer1 then has two users, so enabling and disabling
// "the stepper interrupt" depends on which of them is active.
void st_isr_enable();
void st_isr_disable();
#define ENABLE_STEPPER_DRIVER_INTERRUPT()  st_isr_enable()
#define DISABLE_STEPPER_DRIVER_INTERRUPT() st_isr_disable()

// Planner: may the block that is being planned right now run on the time-sliced path?
#ifdef FTS_HOMING
// (xy: it moves X or Y)
bool st_fts_block_allowed(bool xy);
// ... and without delay and shaper on any axis (BLOCK_FLAG_FTS_DIRECT)? The blocks that the stock
// interrupt ran before: planned while homing, probing or with an end stop checked.
bool st_fts_block_direct();
// homeaxis() is running (returns the previous state): its blocks are direct whoever called it.
bool st_fts_set_homing(bool on);
// A block has been planned: if the motors stand still, it is taken now and not at the next 1 ms tick.
void st_fts_kick();
#else
bool st_fts_block_allowed();
#endif
// G80: the next planned block is a travel between two probe points and may run on the
// time-sliced path although bed levelling is in progress.
void st_fts_set_mbl_travel(bool on);
// True while steps are still on their way to the motors although the planner is empty.
bool st_fts_busy();
#ifdef FTS_EVENT
// M960: counts since the last report (X / Y steps over 20 us late, time line shifts, ...), then cleared
void st_fts_ev_report();
#endif
// For the power panic handler, which runs from INT4 and may have interrupted the producer:
// that producer never resumes, so let the next tick start a new one.
void st_fts_after_isr_abort();
// A saved print resumes from the first block whose E motion the motors have not finished. The
// planner no longer holds the blocks (20 to 40 ms of motion) that the generator is done with;
// these stand in for it, with interrupts off:
// - planner_calc_sd_length(): the length of their G-code
uint16_t st_fts_unstepped_sdlen();
// - save_planner_global_state(): the block to resume from, the first of them or current_block
//   (NULL if neither). Also counts E in its frame, before planner_abort_hard() reads it.
struct block_resume_t { // the members of block_t from gcode_start_position on
  float gcode_start_position[NUM_AXIS];
  uint16_t segment_idx;
  uint16_t gcode_feedrate;
  uint16_t sdlen;
  int8_t co_obj;
};
const block_resume_t *st_fts_resume_block();
// - co_rewind(): the M486 object of the block a resume starts from, -2 with no such block
int8_t st_fts_resume_obj();
// M572 W: half width of the pressure advance triangle in ticks (1 ms), 0..FTS_PA_HALF
void st_fts_set_pa_smooth(uint8_t half);
// Pressure advance is smoothed (M572 W half width > 1 tick): the planner then skips linear advance's E jerk cap.
bool st_fts_pa_smoothed();
// - planner_add_sd_length() with the planner empty: the length goes to the last block taken
void st_fts_add_sd_length(uint16_t sdlen);
// Harmonic compensation table of X or Y: 32 shifts in 1/256 step, see fts_core.h.
// from/full/max: speeds in 1/256 step per ms between which the table fades in, and from which
// it is off again (see fts_hc_gate). False = table too large.
bool st_fts_set_harmonics(uint8_t axis, const int8_t *d, uint16_t from, uint16_t full, uint16_t max);
// The table index of X or Y (0..31, one per 1/8 step): read, or set after steps the stepper did
// not make itself (homing). Set waits for the motors to stop.
uint8_t st_fts_hc_get_index(uint8_t axis);
void st_fts_hc_set_index(uint8_t axis, uint8_t idx);
// Set the input shaper (types: see fts_shapers.h, 0 = none). Waits for the motors to stop.
// Returns false when a shaper does not fit (frequency too low); shaping is then off.
bool st_fts_set_shaper(uint8_t type_x, float freq_x, uint8_t type_y, float freq_y);
#ifdef FTS_EXCITE
// The same while printing, without a stop; takes over when the axis stands still (fts_set_taps_live):
// 1 accepted, 0 the last change still waits, 2 not possible without a stop (st_fts_set_shaper)
uint8_t st_fts_set_shaper_live(uint8_t type_x, float freq_x, uint8_t type_y, float freq_y);
#endif
#ifdef FTS_EXCITE
// Resonance test (fts_excite() in fts_core.h): a sine of amp/256 steps on one axis, f =
// dphase * 1000 / 65536 Hz. Starts from rest (waits for the planner and the pipeline); false if
// a move was queued meanwhile. amp 0 ramps down and ends it, back at the start position.
bool st_fts_excite(uint8_t axis, uint16_t dphase, uint16_t amp);
bool st_fts_exciting();
#endif
#else
#define ENABLE_STEPPER_DRIVER_INTERRUPT()  TIMSK1 |= (1<<OCIE1A)
#define DISABLE_STEPPER_DRIVER_INTERRUPT() TIMSK1 &= ~(1<<OCIE1A)
#endif

#ifdef ABORT_ON_ENDSTOP_HIT_FEATURE_ENABLED
extern bool abort_on_endstop_hit;
#endif

// Initialize and start the stepper motor subsystem
void st_init();

// Interrupt Service Routines

void isr();

// Block until all buffered steps are executed
void st_synchronize();

// Set current position in steps
void st_set_position(const long *pos);
void st_set_e_position(const long &e);

// Get current position in steps
long st_get_position(uint8_t axis);

// Get current x and y position in steps
void st_get_position_xy(long &x, long &y);

// Get current position in mm
float st_get_position_mm(uint8_t axis);


// Call this function just before re-enabling the stepper driver interrupt and the global interrupts
// to avoid a stepper timer overflow.
void st_reset_timer();

void checkHitEndstops(); //call from somewhere to create an serial error message with the locations the endstops where hit, in case they were triggered
bool endstops_hit_on_purpose(); //avoid creation of the message, i.e. after homing and before a routine call of checkHitEndstops();
bool endstop_z_hit_on_purpose();


bool enable_endstops(bool check); // Enable/disable endstop checking. Return the old value.
bool enable_z_endstop(bool check);
void invert_z_endstop(bool endstop_invert);

void checkStepperErrors(); //Print errors detected by the stepper

extern block_t *current_block;  // A pointer to the block currently being traced
extern volatile long count_position[NUM_AXIS];

void quickStop();
#if defined(DIGIPOTSS_PIN) && DIGIPOTSS_PIN > -1
void digitalPotWrite(int address, int value);
#endif //defined(DIGIPOTSS_PIN) && DIGIPOTSS_PIN > -1

#ifndef TMC2130
void microstep_ms(uint8_t driver, int8_t ms1, int8_t ms2);
void microstep_mode(uint8_t driver, uint8_t stepping);
void st_current_init();
void st_current_set(uint8_t driver, int current);
void microstep_init();
void microstep_readings();
#endif //!TMC2130

#ifdef BABYSTEPPING
  void babystep(const uint8_t axis,const bool direction); // perform a short step with a single stepper motor, outside of any convention
#endif

#endif
