/*
  planner.h - buffers movement commands and manages the acceleration profile plan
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

// This module is to be considered a sub-module of stepper.c. Please don't include
// this file from any other module.

#ifndef planner_h
#define planner_h

#include "Marlin.h"

#ifdef FTS_STEPPER
// The planner keeps squared speeds ((mm/s)^2) in entry_speed / max_entry_speed and speed_factor squared
// (see pv_of_speed() in planner.cpp): no square root per queued block. Stock builds keep speeds.
#define PLANNER_SQUARED
#endif

enum BlockFlag {
    // Planner flag to recalculate trapezoids on entry junction.
    // This flag has an optimization purpose only.
    BLOCK_FLAG_RECALCULATE = 1,
    // Planner flag for nominal speed always reached. That means, the segment is long enough, that the nominal speed
    // may be reached if accelerating from a safe speed (in the regard of jerking from zero speed).
    BLOCK_FLAG_NOMINAL_LENGTH = 2,
    // If set, the machine will start from a halt at the start of this block,
    // respecting the maximum allowed jerk.
    BLOCK_FLAG_START_FROM_FULL_HALT = 4,
    // If set, the stepper interrupt expects, that the number of steps to tick will be lower
    // than 32767, therefore the DDA algorithm may run with 16bit resolution only.
    // In addition, the stepper routine will not do any end stop checking for higher performance.
    BLOCK_FLAG_DDA_LOWRES = 8,
    // Block starts with Zeroed E counter
    BLOCK_FLAG_E_RESET = 16,
    // Block runs on the time-sliced stepper (FTS_STEPPER builds): planned with endstops off.
    BLOCK_FLAG_FTS = 32,
    // The block's trapezoid has been computed: calculate_trapezoid_for_block() may skip the
    // computation when the rates come out the same as stored (optimization only).
    BLOCK_FLAG_TRAPEZOID_SET = 64,
    // FTS_HOMING: the block runs with no axis delayed or shaped (planned while homing or probing, the
    // moves the stock interrupt made before).
    BLOCK_FLAG_FTS_DIRECT = 128,
};

union dda_isteps_t
{
  int32_t     wide;
  struct {
    int16_t   lo;
    int16_t   hi;
  };
};

union dda_usteps_t
{
  uint32_t    wide;
  struct {
    uint16_t  lo;
    uint16_t  hi;
  };
};

// This struct is used when buffering the setup for each linear movement "nominal" values are as specified in
// the source g-code and may never actually be reached if acceleration management is active.
typedef struct {
  // Fields used by the bresenham algorithm for tracing the line
  // steps_x.y,z, step_event_count, acceleration_rate, direction_bits and active_extruder are set by plan_buffer_line().
  dda_isteps_t steps[NUM_AXIS];             // Step count along each axis
  dda_usteps_t step_event_count;            // The number of step events required to complete this block
  // The acceleration rate used for acceleration calculation: accel [steps/s^2] * 2^24 / (F_CPU/8).
  // 24 bits, as MUL24x24R24() in the stepper takes; plan_buffer_line() saturates it.
  __uint24 acceleration_rate;
  unsigned char direction_bits;             // The direction bit set for this block (refers to *_DIRECTION_BIT in config.h)
  // accelerate_until and decelerate_after are set by calculate_trapezoid_for_block() and they need to be synchronized with the stepper interrupt controller.
  // Not set for a block of the time-sliced stepper with nominal_rate < 2^16: until the block is taken
  // they hold its entry and exit planner speeds (float bits), see planner_fts_trapezoid().
  uint32_t accelerate_until;                // The index of the step event on which to stop acceleration
  uint32_t decelerate_after;                // The index of the step event on which to start decelerating

  // Fields used by the motion planner to manage acceleration
//  float speed_x, speed_y, speed_z, speed_e;        // Nominal mm/sec for each axis
  // The nominal speed for this block in mm/sec.
  // This speed may or may not be reached due to the jerk and acceleration limits.
  // Kept only for AUTOTEMP (getHighESpeed()); plan_buffer_line() has it as a local otherwise.
#ifdef AUTOTEMP
  float nominal_speed;
#endif
  // Entry speed at previous-current junction in mm/sec (squared with PLANNER_SQUARED, as max_entry_speed),
  // respecting the acceleration and jerk limits.
  // The entry speed limit of the current block equals the exit speed of the preceding block.
  float entry_speed;
  // Maximum allowable junction entry speed in mm/sec. This value is also a maximum exit speed of the previous block.
  float max_entry_speed;
  // 2 * acceleration [mm/sec^2] * total travel of this block [mm]. The planner passes need only this
  // product (see max_allowable_entry_speed_block() in planner.cpp), so the two factors are not stored.
  float acceleration_mm_x2;

  // Bit flags defined by the BlockFlag enum.
  uint8_t flag;

  // Settings for the trapezoid generator (runs inside an interrupt handler).
  // Changing the following values in the planner needs to be synchronized with the interrupt handler by disabling the interrupts.
  uint32_t nominal_rate;              // The nominal step rate for this block in step_events/sec
  // The stepper reads 16 bits of these two (calc_timer() caps the rate at MAX_STEP_FREQUENCY);
  // calculate_trapezoid_for_block() saturates them.
  uint16_t initial_rate;              // The jerk-adjusted step rate at start of block
  uint16_t final_rate;                // The minimal rate at exit
  uint32_t acceleration_steps_per_s2; // acceleration steps/sec^2
  uint8_t fan_speed; // Print fan speed, ranges from 0 to 255
  volatile char busy;


  // Pre-calculated division for the calculate_trapezoid_for_block() routine to run faster: steps/mm along
  // the path (rate = speed * speed_factor). Squared with PLANNER_SQUARED.
  float speed_factor;

#ifdef LIN_ADVANCE
  bool use_advance_lead;            // Whether the current block uses LA
#endif
#ifdef LA_STOCK
  uint16_t advance_rate,            // Step-rate for extruder speed
           max_adv_steps,           // max. advance steps to get cruising speed pressure (not always nominal_speed!)
           final_adv_steps;         // advance steps due to exit speed
  uint8_t advance_step_loops;       // Number of stepper ticks for each advance isr
  float adv_comp;                   // Precomputed E compression factor
#endif

  // Save/recovery state data
  float gcode_start_position[NUM_AXIS]; // Start (abs mm) of the original Gcode instruction
  uint16_t segment_idx;             // The segment of a line split for mesh leveling, or the place on an arc (mc_arc)
  uint16_t gcode_feedrate;          // Default and/or move feedrate
  uint16_t sdlen;                   // Length of the Gcode instruction
#ifdef FTS_STEPPER
  int8_t co_obj;                    // M486 object the move belongs to (-1: none)
#endif
} block_t;

#ifdef LIN_ADVANCE
extern float extruder_advance_K;    // Linear-advance K factor
#endif

// Initialize the motion plan subsystem
void plan_init();

/// Extracting common call of
/// plan_buffer_line(current_position[X_AXIS], current_position[Y_AXIS], current_position[Z_AXIS], current_position[3], ...
/// saves almost 5KB.
/// The performance penalty is negligible, since these planned lines are usually maintenance moves with the extruder.
void plan_buffer_line_curposXYZE(float feed_rate);

void plan_buffer_line_destinationXYZE(float feed_rate);

void plan_set_position_curposXYZE();

void plan_buffer_line(float x, float y, float z, const float &e, float feed_rate, const float* gcode_start_position = NULL, uint16_t segment_idx = 0);

// Set position. Used for G92 instructions.
void plan_set_position(float x, float y, float z, const float &e);

void plan_set_z_position(const float &z);
void plan_set_e_position(const float &e);

// Reset the E position to zero at the start of the next segment
void plan_reset_next_e();

inline void set_current_to_destination() { memcpy(current_position, destination, sizeof(current_position)); }
inline void set_destination_to_current() { memcpy(destination, current_position, sizeof(destination)); }

extern bool e_active();

void check_axes_activity();

// Use M203 to override by software
extern float* max_feedrate;


// Use M201 to override by software
extern uint32_t* max_acceleration_mm_per_s2;
extern uint32_t max_acceleration_steps_per_s2[NUM_AXIS];
#if defined(FTS_STEPPER) || defined(HOMING_AUTOTUNE)
// mm/s^2, 0 = off. Set: moves without E use it instead of M204 T, and X and Y are not capped
// by M201 (Z and E still are). For shaped travel (G80 between probe points) and HOMING_AUTOTUNE homing.
extern float plan_travel_accel_override;
#endif
#ifdef FTS_STEPPER
// The trapezoid of a block the time-sliced stepper takes (busy set): computed from the block's
// initial and final rate, which the planner no longer changes, or read from the block.
void planner_fts_trapezoid(block_t *block, uint32_t *accelerate_until, uint32_t *decelerate_after);
#endif

extern long position[NUM_AXIS];
#ifdef JUNCTION_DEVIATION
extern float planner_junction_deviation; // mm, 0 = per-axis jerk at joints (M205 J)
#endif


#ifdef AUTOTEMP
    extern bool autotemp_enabled;
    extern float autotemp_max;
    extern float autotemp_min;
    extern float autotemp_factor;
#endif


// Check for BLOCK_BUFFER_SIZE requirements
static_assert(!(BLOCK_BUFFER_SIZE & (BLOCK_BUFFER_SIZE - 1)),
              "BLOCK_BUFFER_SIZE must be a power of two");
static_assert(BLOCK_BUFFER_SIZE <= (UINT8_MAX>>1),
              "BLOCK_BUFFER_SIZE too large for uint8_t");

extern block_t block_buffer[BLOCK_BUFFER_SIZE];            // A ring buffer for motion instfructions
// Index of the next block to be pushed into the planner queue.
extern volatile uint8_t block_buffer_head;
// Index of the first block in the planner queue.
// This is the block, which is being currently processed by the stepper routine,
// or which is first to be processed by the stepper routine.
extern volatile uint8_t block_buffer_tail;
// Called when the current block is no longer needed. Discards the block and makes the memory
// available for new blocks.
FORCE_INLINE void plan_discard_current_block()
{
  if (block_buffer_head != block_buffer_tail) {
    block_buffer_tail = (block_buffer_tail + 1) & (BLOCK_BUFFER_SIZE - 1);
  }
}

// Gets the current block. This is the block to be exectuted by the stepper routine.
// Mark this block as busy, so its velocities and acceperations will be no more recalculated
// by the planner routine.
// Returns NULL if buffer empty
FORCE_INLINE block_t *plan_get_current_block()
{
  if (block_buffer_head == block_buffer_tail) {
    return(NULL);
  }
  block_t *block = &block_buffer[block_buffer_tail];
  block->busy = true;
  return(block);
}

// Returns true if the buffer has a queued block, false otherwise
FORCE_INLINE bool blocks_queued() {
	return (block_buffer_head != block_buffer_tail);
}

//return the nr of buffered moves
FORCE_INLINE uint8_t moves_planned() {
    return (block_buffer_head + BLOCK_BUFFER_SIZE - block_buffer_tail) & (BLOCK_BUFFER_SIZE - 1);
}

FORCE_INLINE bool planner_queue_full() {
    uint8_t next_block_index = block_buffer_head;
    if (++ next_block_index == BLOCK_BUFFER_SIZE)
        next_block_index = 0;
    return block_buffer_tail == next_block_index;
}

// Reset machine position from stepper counters
extern void planner_reset_position();

// Abort the stepper routine, clean up the block queue,
// wait for the steppers to stop,
// update planner's current position and the current_position of the front end.
extern void planner_abort_hard();
extern bool planner_aborted;

#ifdef PREVENT_DANGEROUS_EXTRUDE
extern int extrude_min_temp;
void set_extrude_min_temp(int temp);
#endif //PREVENT_DANGEROUS_EXTRUDE

void reset_acceleration_rates();
#endif

void update_mode_profile();

// #define PLANNER_DIAGNOSTICS
#ifdef PLANNER_DIAGNOSTICS
// Diagnostic functions to display planner buffer underflow on the display.
extern uint8_t planner_queue_min();
// Diagnostic function: Reset the minimum planner segments.
extern void planner_queue_min_reset();
#endif /* PLANNER_DIAGNOSTICS */

extern void planner_add_sd_length(uint16_t sdlen);

extern uint16_t planner_calc_sd_length();
