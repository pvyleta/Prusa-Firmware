/*
  stepper.c - stepper motor driver: executes motion plans using stepper motors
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

/* The timer calculations of this module informed by the 'RepRap cartesian firmware' by Zack Smith
   and Philipp Tiefenbacher. */

#include "Marlin.h"
#include "bglend.h"
#include "stepper.h"
#include "planner.h"
#include "temperature.h"
#include "ultralcd.h"
#include "lcd.h"
#include "cardreader.h"
#include "speed_lookuptable.h"
#if defined(DIGIPOTSS_PIN) && DIGIPOTSS_PIN > -1
#include <SPI.h>
#endif
#ifdef TMC2130
#include "tmc2130.h"
#endif //TMC2130

#include "Filament_sensor.h"
#include "ConfigurationStore.h"
#include "Prusa_farm.h"

#ifdef DEBUG_STACK_MONITOR
uint16_t SP_min = 0x21FF;
#endif //DEBUG_STACK_MONITOR


/*
 * Stepping macros
 */
#define _STEP_PIN_X_AXIS X_STEP_PIN
#define _STEP_PIN_Y_AXIS Y_STEP_PIN
#define _STEP_PIN_Z_AXIS Z_STEP_PIN
#define _STEP_PIN_E_AXIS E0_STEP_PIN

#ifdef DEBUG_XSTEP_DUP_PIN
#define _STEP_PIN_X_DUP_AXIS DEBUG_XSTEP_DUP_PIN
#endif
#ifdef DEBUG_YSTEP_DUP_PIN
#define _STEP_PIN_Y_DUP_AXIS DEBUG_YSTEP_DUP_PIN
#endif

#ifdef TMC2130
#define STEPPER_MINIMUM_PULSE TMC2130_MINIMUM_PULSE
#define STEPPER_SET_DIR_DELAY TMC2130_SET_DIR_DELAY
#define STEPPER_MINIMUM_DELAY TMC2130_MINIMUM_DELAY
#else
#define STEPPER_MINIMUM_PULSE 2
#define STEPPER_SET_DIR_DELAY 100
#define STEPPER_MINIMUM_DELAY delayMicroseconds(STEPPER_MINIMUM_PULSE)
#endif

#ifdef TMC2130_DEDGE_STEPPING
static_assert(TMC2130_MINIMUM_DELAY 1, // this will fail to compile when non-empty
              "DEDGE implies/requires an empty TMC2130_MINIMUM_DELAY");
#define STEP_NC_HI(axis) TOGGLE(_STEP_PIN_##axis)
#define STEP_NC_LO(axis) //NOP
#else

#define _STEP_HI_X_AXIS  !INVERT_X_STEP_PIN
#define _STEP_LO_X_AXIS  INVERT_X_STEP_PIN
#define _STEP_HI_Y_AXIS  !INVERT_Y_STEP_PIN
#define _STEP_LO_Y_AXIS  INVERT_Y_STEP_PIN
#define _STEP_HI_Z_AXIS  !INVERT_Z_STEP_PIN
#define _STEP_LO_Z_AXIS  INVERT_Z_STEP_PIN
#define _STEP_HI_E_AXIS  !INVERT_E_STEP_PIN
#define _STEP_LO_E_AXIS  INVERT_E_STEP_PIN

#define STEP_NC_HI(axis) WRITE_NC(_STEP_PIN_##axis, _STEP_HI_##axis)
#define STEP_NC_LO(axis) WRITE_NC(_STEP_PIN_##axis, _STEP_LO_##axis)

#endif //TMC2130_DEDGE_STEPPING


#ifdef FTS_STEPPER
#if defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
#error "FTS_STEPPER does not feed the PAT9125 filament sensor with E steps yet"
#endif
// One step on an axis, for the DDA in fts_core.h. With double edge stepping this is one toggle.
#define FTS_STEP_0 do { STEP_NC_HI(X_AXIS); STEPPER_MINIMUM_DELAY; STEP_NC_LO(X_AXIS); } while (0)
#define FTS_STEP_1 do { STEP_NC_HI(Y_AXIS); STEPPER_MINIMUM_DELAY; STEP_NC_LO(Y_AXIS); } while (0)
#define FTS_STEP_2 do { STEP_NC_HI(Z_AXIS); STEPPER_MINIMUM_DELAY; STEP_NC_LO(Z_AXIS); } while (0)
#define FTS_STEP_3 do { STEP_NC_HI(E_AXIS); STEPPER_MINIMUM_DELAY; STEP_NC_LO(E_AXIS); } while (0)
// Above 16 kHz an axis makes two or more steps per interrupt. Keep them 1 us apart; the
// TMC2130 wants at least about 100 ns between edges.
#define FTS_STEP_GAP() __builtin_avr_delay_cycles(16)
#define FTS_STEP_I(a) FTS_STEP_##a
#define FTS_STEP(a) FTS_STEP_I(a)
#include "fts_core.h"
#include "fts_shapers.h"
#endif //FTS_STEPPER
#if defined(FTS_STEPPER) && (defined(FTS_FINE) || defined(FTS_EVENT))
// With FTS_FINE and FTS_EVENT the DDA event / tick boundary runs with interrupts on, so that the
// timed steps are not held up by it. Two other interrupts also run with interrupts on and would
// then hold it up: the temperature manager (Timer5 A, about 1.4 ms every 0.27 s) and the soft PWM
// (Timer2 B). FTS_FINE masks them meanwhile and they come a few microseconds later. With FTS_EVENT
// the frame of compare B masks them for as long as compare B itself is masked (fts_event_avr.h).
// Power panic (INT4) is masked during the boundary too: it never returns, so it must not stop the
// boundary half way through folding the counted steps into the position it saves (nor a Z / E step
// between its pin and its count). With FTS_EVENT it can still come in while the other two are
// masked, outside the boundary: st_fts_after_isr_abort() then lets in the soft PWM; the temperature
// manager stays off until the reset, which is harmless as the handler has switched the heaters off.
#if !defined(SYSTEM_TIMER_2) || TEMP_TIM != 5
#error "FTS_FINE and FTS_EVENT expect the temperature manager on Timer5 and the soft PWM on Timer2"
#endif
#define FTS_IRQ_HOLD() \
  const uint8_t fts_m5 = TIMSK5, fts_m2 = TIMSK2, fts_int4 = EIMSK & _BV(INT4); \
  TIMSK5 = fts_m5 & (uint8_t)~_BV(OCIE5A); TIMSK2 = fts_m2 & (uint8_t)~_BV(OCIE2B); \
  EIMSK &= (uint8_t)~_BV(INT4)
// with interrupts disabled again. Only the INT4 bit is put back, nothing else in EIMSK.
#define FTS_IRQ_RELEASE() do { TIMSK5 = fts_m5; TIMSK2 = fts_m2; EIMSK |= fts_int4; } while (0)
#endif
#if defined(FTS_STEPPER) && defined(FTS_FINE)
// Exact step times for X and Y (fts_fine_avr.h): the steps are pin toggles on PC0 / PC1 with
// the direction on PL0 / PL1.
#ifndef TMC2130_DEDGE_STEPPING
#error "FTS_FINE needs TMC2130 double edge stepping"
#endif
#if X_STEP_PIN != 37 || Y_STEP_PIN != 36 || X_DIR_PIN != 49 || Y_DIR_PIN != 48
#error "FTS_FINE expects the step and direction pins of the Einsy RAMBo"
#endif
#define FTS_FINE_DIR_XOR ((INVERT_X_DIR ? 0 : 1) | (INVERT_Y_DIR ? 0 : 2))
#define FTS_FINE_HOLD() FTS_IRQ_HOLD()
#define FTS_FINE_RELEASE() FTS_IRQ_RELEASE()
#define FTS_FINE_IMPLEMENTATION
#include "fts_fine_avr.h"
#endif
#if defined(FTS_STEPPER) && defined(FTS_EVENT)
// Event-driven stepping (fts_event_avr.h): one interrupt per X / Y step at its exact time, Z
// and E from the tick interrupt. Steps are pin toggles on PC0-PC3, directions on port L.
#if defined(FTS_FINE)
#error "FTS_EVENT replaces FTS_FINE"
#endif
#ifndef TMC2130_DEDGE_STEPPING
#error "FTS_EVENT needs TMC2130 double edge stepping"
#endif
#if X_STEP_PIN != 37 || Y_STEP_PIN != 36 || Z_STEP_PIN != 35 || E0_STEP_PIN != 34 || \
    X_DIR_PIN != 49 || Y_DIR_PIN != 48 || Z_DIR_PIN != 47 || E0_DIR_PIN != 43
#error "FTS_EVENT expects the step and direction pins of the Einsy RAMBo"
#endif
#define EV_STEP_Z 2 // PC2
#define EV_STEP_E 3 // PC3
#define EV_DIR_Z 2  // PL2
#define EV_DIR_E 6  // PL6
#define EV_DIR_XOR ((INVERT_X_DIR ? 0 : 0x01) | (INVERT_Y_DIR ? 0 : 0x02) | \
                    (INVERT_Z_DIR ? 0 : 0x04) | (INVERT_E0_DIR ? 0 : 0x40))
// The tick boundary must not be held up by more than a fraction of its 1 ms lead.
// The temperature manager and the soft PWM are masked by the frame of compare B, for as long as
// compare B is (fts_event_avr.h); here only power panic.
#define FTS_EVENT_HOLD() const uint8_t fts_int4 = EIMSK & _BV(INT4); EIMSK &= (uint8_t)~_BV(INT4)
#define FTS_EVENT_RELEASE() EIMSK |= fts_int4
static void st_fts_ev_after_produce();
#ifdef FTS_HOMING
// Homing and probing on this path (issue 201): a move that ends at an end stop. The checks are the stock
// interrupt's (stepper_check_endstops()), made by the step that would run into the stop: see
// st_fts_xy_endstop_hit(), st_fts_z_endstop() and EV_ENDSTOPS in fts_event_avr.h.
#if !defined(TMC2130) || !defined(TMC2130_SG_HOMING)
#error "FTS_HOMING expects the Einsy RAMBo: X and Y home on the TMC2130 stall outputs"
#endif
#define EV_ENDSTOPS
static void st_fts_xy_endstop_hit(uint8_t axis);
static bool st_fts_z_endstop(bool neg);
static void st_fts_tick_hook();
#define EV_XY_ENDSTOP_HIT(axis) st_fts_xy_endstop_hit(axis)
#define EV_Z_ENDSTOP(neg) st_fts_z_endstop(neg)
#define FTS_EVENT_TICK_HOOK() st_fts_tick_hook()
#endif
#ifdef TMC2130
// crash detection, sampled once per tick (not while the producer runs: it may stop the print)
#ifndef FTS_HOMING
#define FTS_EVENT_TICK_HOOK() tmc2130_st_isr()
#endif
// the X and Y step interrupts latch the stall outputs in between (PINK bits, low active)
#if X_TMC2130_DIAG != 64 || Y_TMC2130_DIAG != 69
#error "FTS_EVENT expects the TMC2130 stall outputs of the Einsy RAMBo"
#endif
#define EV_STALL_X 2 // PK2
#define EV_STALL_Y 7 // PK7
#define EV_STALL_LATCH tmc2130_diag_latch
#else
#define FTS_EVENT_TICK_HOOK() do {} while (0)
#endif
#define FTS_EVENT_AFTER_PRODUCE() st_fts_ev_after_produce()
#define FTS_EVENT_IDLE_TICK() do {} while (0)
#ifndef FTS_HOMING
#define FTS_EVENT_SHARED_COMPA
#else
// Every block runs on the time-sliced path: the stock interrupt is not built.
#define FTS_NO_STOCK
#endif
#define FTS_EVENT_IMPLEMENTATION
#include "fts_event_avr.h"
#endif
#if defined(FTS_HOMING) && !(defined(FTS_STEPPER) && defined(FTS_EVENT))
#error "FTS_HOMING needs FTS_STEPPER with FTS_EVENT"
#endif
#if defined(FTS_STEPPER) && defined(FTS_HARMONICS)
// The stock interrupt keeps the electrical index of the harmonic compensation in step.
#define FTS_HC_TRACK(axis) fts_hc_idx[axis] = (fts_hc_idx[axis] + count_direction[axis]) & 31
#else
#define FTS_HC_TRACK(axis)
#endif
#if defined(FTS_STEPPER) && defined(FTS_HARMONICS) && defined(FTS_EVENT)
#define FTS_HC_TRACK_Z() FTS_HC_TRACK(Z_AXIS)
#else
#define FTS_HC_TRACK_Z()
#endif

//===========================================================================
//=============================public variables  ============================
//===========================================================================
block_t *current_block;  // A pointer to the block currently being traced

//===========================================================================
//=============================private variables ============================
//===========================================================================
//static makes it inpossible to be called from outside of this file by extern.!

// Variables used by The Stepper Driver Interrupt
#ifndef FTS_NO_STOCK
static unsigned char out_bits;         // The next stepping-bits to be output
BG_LEND static dda_isteps_t counter[NUM_AXIS]; // Counter variables for the bresenham line tracer
volatile dda_usteps_t step_events_completed; // The number of step events executed in the current block
static uint32_t  acceleration_time, deceleration_time;
static uint16_t acc_step_rate; // needed for deccelaration start point
static uint8_t  step_loops;
static uint16_t OCR1A_nominal;
static uint8_t  step_loops_nominal;
#endif

#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
volatile long endstops_trigsteps[3]={0,0,0};
#endif //VERBOSE_CHECK_HIT_ENDSTOPS

static volatile uint8_t endstop_hit = 0;
#ifdef ABORT_ON_ENDSTOP_HIT_FEATURE_ENABLED
bool abort_on_endstop_hit = false;
#endif
#ifdef MOTOR_CURRENT_PWM_XY_PIN
  int motor_current_setting[3] = DEFAULT_PWM_MOTOR_CURRENT;
  int motor_current_setting_silent[3] = DEFAULT_PWM_MOTOR_CURRENT;
  int motor_current_setting_loud[3] = DEFAULT_PWM_MOTOR_CURRENT_LOUD;
#endif

#ifndef FTS_NO_STOCK
static uint8_t endstop = 0;
static uint8_t old_endstop = 0;
#endif

static bool check_endstops = true;

static bool check_z_endstop = false;
static bool z_endstop_invert = false;

BG_LEND volatile long count_position[NUM_AXIS];
volatile signed char count_direction[NUM_AXIS] = { 1, 1, 1, 1};

#ifdef FTS_STEPPER
#if defined(FTS_FINE) || defined(FTS_EVENT)
// read by the shared TIMER1_COMPA vector (assembler)
extern "C" { __attribute__((used, externally_visible)) volatile uint8_t fts_mode; }
#else
static volatile uint8_t fts_mode;      // Timer1 is run by the time-sliced path
#endif
static volatile uint8_t fts_producing; // the producer is running (it is not reentrant)
#ifndef FTS_NO_STOCK
static volatile uint8_t fts_to_stock;  // the next block wants the stock interrupt
static bool fts_on = true;             // use the time-sliced path for print moves (off only in the power panic handler)
#endif
BG_LEND static fts_block_t fts_blk;    // the block the generator is working on
static void st_fts_takeover();

// A print that is stopped and saved (pause, crash, filament runout, power panic) has to resume
// from the first block that the motors have not finished, as stock resumes from the block it
// is stepping. The generator is done with a block, and the planner drops it, 20 to 40 ms before
// the motors are (the delay lines and the segment queue), so what the save needs from such a
// block is kept here until its E motion has been stepped.
struct fts_done_t {
  block_resume_t r;
  int32_t e_frame; // fts_e_shift while the generator worked on the block: its E frame
  uint8_t tick;    // the tick that steps the end of its E motion (fts_e_tick())
};
// Field by field: one memcpy from gcode_start_position on would read past that array.
static void fts_resume_copy(block_resume_t &r, const block_t *b)
{
  memcpy(r.gcode_start_position, b->gcode_start_position, sizeof(r.gcode_start_position));
  r.segment_idx = b->segment_idx;
  r.gcode_feedrate = b->gcode_feedrate;
  r.sdlen = b->sdlen;
  r.co_obj = b->co_obj;
}
#define FTS_DONE_Q 8 // power of 2. With more blocks than that in the pipeline (shorter than about
                     // 4 ms each) the oldest are forgotten: a resume then starts a few blocks late.
BG_LEND static fts_done_t fts_done[FTS_DONE_Q];
static uint8_t fts_done_head, fts_done_tail; // the producer adds, st_fts_retire() forgets
// A block with a G92 E0 (BLOCK_FLAG_E_RESET) moves count_position[E] when the generator takes
// it, before the motors have reached it: the sum of those moves (it wraps, only differences
// count).
static int32_t fts_e_shift;
static void st_fts_retire();
#endif

#ifdef LA_STOCK
  void advance_isr_scheduler();
  void advance_isr();

  static const uint16_t ADV_NEVER      = 0xFFFF;
  static const uint8_t  ADV_INIT       = 0b01; // initialize LA
  static const uint8_t  ADV_ACC_VARY   = 0b10; // varying acceleration phase

  static uint16_t nextMainISR;
  static uint16_t nextAdvanceISR;

  static uint16_t main_Rate;
  static uint16_t eISR_Rate;
  static uint32_t eISR_Err;

  static uint16_t current_adv_steps;
  static uint16_t target_adv_steps;

  static int8_t e_steps;        // scheduled e-steps during each isr loop
  static uint8_t e_step_loops;  // e-steps to execute at most in each isr loop
  static uint8_t e_extruding;   // current move is an extrusion move
  static int8_t LA_phase;       // LA compensation phase

  #define _NEXT_ISR(T)    main_Rate = nextMainISR = T
#else
  #define _NEXT_ISR(T)    OCR1A = T
#endif

#ifdef DEBUG_STEPPER_TIMER_MISSED
extern bool stepper_timer_overflow_state;
extern uint16_t stepper_timer_overflow_last;
#endif /* DEBUG_STEPPER_TIMER_MISSED */

//===========================================================================
//=============================functions         ============================
//===========================================================================

void checkHitEndstops()
{
 if(endstop_hit) {
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
    SERIAL_ECHO_START;
    SERIAL_ECHORPGM(PSTR("Endstops Hit"));
    for (uint8_t axis = 0; axis < E_AXIS; axis++) // XYZ
    {
        if(endstop_hit & _BV(axis)) {
            SERIAL_ECHO(' ');
            SERIAL_ECHO(char('X' + axis));
            SERIAL_ECHO(':');
            SERIAL_ECHO(float(endstops_trigsteps[axis]) / cs.axis_steps_per_mm[axis]);
        }
    }
   SERIAL_ECHOLN("");
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
   endstop_hit = 0;
#if defined(ABORT_ON_ENDSTOP_HIT_FEATURE_ENABLED) && defined(SDSUPPORT)
   if (abort_on_endstop_hit)
   {
     card.sdprinting = false;
     card.closefile();
     quickStop();
     setTargetHotend(0);
   }
#endif
 }
}

bool endstops_hit_on_purpose()
{
  uint8_t old = endstop_hit;
  endstop_hit = 0;
  return old;
}

bool endstop_z_hit_on_purpose()
{
  bool hit = endstop_hit & _BV(Z_AXIS);
CRITICAL_SECTION_START;
  endstop_hit &= ~_BV(Z_AXIS);
CRITICAL_SECTION_END;
  return hit;
}

#ifdef FTS_HOMING
static uint8_t fts_z_stop_last; // what st_fts_z_endstop() read before the last Z step
#endif

bool enable_endstops(bool check)
{
  bool old = check_endstops;
#ifdef FTS_HOMING
  // The step interrupts of the time-sliced path read these. Switched on: the two samples in a row
  // that a stop takes start anew.
  CRITICAL_SECTION_START;
  if (check && !old) { ev_pink[0] = ev_pink[1] = 0xff; fts_z_stop_last = 0; }
  ev_arm_xy = check;
  check_endstops = check;
  CRITICAL_SECTION_END;
#else
  check_endstops = check;
#endif
  return old;
}

bool enable_z_endstop(bool check)
{
	bool old = check_z_endstop;
#ifdef FTS_HOMING
	// (the Z steps of the time-sliced path read these with interrupts off)
	{
		CRITICAL_SECTION_START;
		if (check && !old) fts_z_stop_last = 0;
		check_z_endstop = check;
		CRITICAL_SECTION_END;
	}
#else
	check_z_endstop = check;
#endif
CRITICAL_SECTION_START;
	endstop_hit &= ~_BV(Z_AXIS);
CRITICAL_SECTION_END;
	return old;
}

#ifdef FTS_HOMING
// X or Y of the time-sliced path stalled on two steps in a row with the end stops checked
// (stepper_check_endstops(): both directions of X and Y stop on the stall output). From its step
// interrupt, interrupts off; the motors are stopped right after (ev_halt).
static void st_fts_xy_endstop_hit(uint8_t axis)
{
  endstop_hit |= _BV(axis);
}

// Before every Z step of the time-sliced path, interrupts off: true when this is the second sample in
// a row that shows a stop. The conditions are those of stepper_check_endstops() for a block that
// moves Z, with its two samples: one for the PINDA (going down, or either way while the Z end stop is
// checked "no matter what"), one for the stall output going up.
static bool st_fts_z_endstop(bool neg)
{
  if (!check_endstops && !check_z_endstop) return false;
  bool stall = !READ(Z_TMC2130_DIAG);
#ifdef TMC2130_STEALTH_Z
  if ((tmc2130_mode == TMC2130_MODE_SILENT) && !(tmc2130_sg_homing_axes_mask & 0x04)) stall = false;
#endif //TMC2130_STEALTH_Z
  uint8_t now = 0;
  if (check_z_endstop || neg) {
    if ((READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING) || stall) now = 1;
  } else if (stall) now = 2;
  const uint8_t hit = now & fts_z_stop_last;
  fts_z_stop_last = now;
  if (!hit) return false;
  endstop_hit |= _BV(Z_AXIS);
  return true;
}

// Once per tick, outside the producer (where a crash may stop the print too).
static void st_fts_tick_hook()
{
  if (ev_stop) {
    // An end stop stopped the motors. The rest of that move goes here: the steps planned but not
    // made come off the position, the pipeline is emptied and the block it was working on is dropped,
    // as the stock interrupt ends the block it is stepping. (A block that the generator has started
    // after the one that hit the stop is dropped with it; homing and probing wait for each move.)
    cli();
    fts_ev_flush();
    sei();
    fts_flush();
  }
  tmc2130_st_isr();
}
#endif //FTS_HOMING

void invert_z_endstop(bool endstop_invert)
{
  z_endstop_invert = endstop_invert;
}

//         __________________________
//        /|                        |\     _________________         ^
//       / |                        | \   /|               |\        |
//      /  |                        |  \ / |               | \       s
//     /   |                        |   |  |               |  \      p
//    /    |                        |   |  |               |   \     e
//   +-----+------------------------+---+--+---------------+----+    e
//   |               BLOCK 1            |      BLOCK 2          |    d
//
//                           time ----->
//
//  The trapezoid is the shape the speed curve over time. It starts at block->initial_rate, accelerates
//  first block->accelerate_until step_events_completed, then keeps going at constant speed until
//  step_events_completed reaches block->decelerate_after after which it decelerates until the trapezoid generator is reset.
//  The slope of acceleration is calculated using v = u + at where t is the accumulated timer values of the steps so far.

#ifndef FTS_NO_STOCK
uint8_t last_dir_bits = 0;
#endif

#ifdef BACKLASH_X
uint8_t st_backlash_x = 0;
#endif //BACKLASH_X
#ifdef BACKLASH_Y
uint8_t st_backlash_y = 0;
#endif //BACKLASH_Y

#ifndef FTS_NO_STOCK
// "The Stepper Driver Interrupt" - This timer interrupt is the workhorse.
// It pops blocks from the block_buffer and executes them by pulsing the stepper pins appropriately.
#if defined(FTS_STEPPER) && (defined(FTS_FINE) || defined(FTS_EVENT))
// With FTS_FINE / FTS_EVENT the vector is shared with the timed steps of the time-sliced path; the stock
// interrupt is entered from there (see the end of this file) when that path is not active.
extern "C" void __vector_fts_stock(void) __attribute__((signal, used, externally_visible));
void __vector_fts_stock(void) {
#else
ISR(TIMER1_COMPA_vect) {
#endif
#ifdef DEBUG_STACK_MONITOR
	uint16_t sp = SPL + 256 * SPH;
	if (sp < SP_min) SP_min = sp;
#endif //DEBUG_STACK_MONITOR

#ifdef LA_STOCK
    advance_isr_scheduler();
#else
    isr();
#endif

  // Don't run the ISR faster than possible
  // Is there a 8us time left before the next interrupt triggers?
  if (OCR1A < TCNT1 + 16) {
#ifdef DEBUG_STEPPER_TIMER_MISSED
    // Verify whether the next planned timer interrupt has not been missed already.
    // This debugging test takes < 1.125us
    // This skews the profiling slightly as the fastest stepper timer
    // interrupt repeats at a 100us rate (10kHz).
    if (OCR1A + 40 < TCNT1) {
      // The interrupt was delayed by more than 20us (which is 1/5th of the 10kHz ISR repeat rate).
      // Give a warning.
      stepper_timer_overflow_state = true;
      stepper_timer_overflow_last = TCNT1 - OCR1A;
      // Beep, the beeper will be cleared at the stepper_timer_overflow() called from the main thread.
      WRITE(BEEPER, HIGH);
    }
#endif
    // Fix the next interrupt to be executed after 8us from now.
    OCR1A = TCNT1 + 16;
  }
}

FORCE_INLINE void stepper_next_block()
{
  // Anything in the buffer?
  //WRITE_NC(LOGIC_ANALYZER_CH2, true);
  current_block = plan_get_current_block();
#ifdef FTS_STEPPER
  if (current_block != NULL && (current_block->flag & BLOCK_FLAG_FTS)) {
    // This block belongs to the time-sliced path. The motors stand still here, so hand
    // Timer1 over and let this interrupt idle.
    current_block = NULL;
    st_fts_takeover();
  }
#endif
  if (current_block != NULL) {
#ifdef BACKLASH_X
	if (current_block->steps[X_AXIS].wide)
	{ //X-axis movement
		if ((current_block->direction_bits ^ last_dir_bits) & 1)
		{
			printf_P(PSTR("BL %d\n"), (current_block->direction_bits & 1)?st_backlash_x:-st_backlash_x);
			if (current_block->direction_bits & 1)
				WRITE_NC(X_DIR_PIN, INVERT_X_DIR);
			else
				WRITE_NC(X_DIR_PIN, !INVERT_X_DIR);
			delayMicroseconds(STEPPER_SET_DIR_DELAY);
			for (uint8_t i = 0; i < st_backlash_x; i++)
			{
				STEP_NC_HI(X_AXIS);
				STEPPER_MINIMUM_DELAY;
				STEP_NC_LO(X_AXIS);
				_delay_us(900); // hard-coded jerk! *bad*
			}
		}
		last_dir_bits &= ~1;
		last_dir_bits |= current_block->direction_bits & 1;
	}
#endif
#ifdef BACKLASH_Y
	if (current_block->steps[Y_AXIS].wide)
	{ //Y-axis movement
		if ((current_block->direction_bits ^ last_dir_bits) & 2)
		{
			printf_P(PSTR("BL %d\n"), (current_block->direction_bits & 2)?st_backlash_y:-st_backlash_y);
			if (current_block->direction_bits & 2)
				WRITE_NC(Y_DIR_PIN, INVERT_Y_DIR);
			else
				WRITE_NC(Y_DIR_PIN, !INVERT_Y_DIR);
			delayMicroseconds(STEPPER_SET_DIR_DELAY);
			for (uint8_t i = 0; i < st_backlash_y; i++)
			{
				STEP_NC_HI(Y_AXIS);
				STEPPER_MINIMUM_DELAY;
				STEP_NC_LO(Y_AXIS);
				_delay_us(900); // hard-coded jerk! *bad*
			}
		}
		last_dir_bits &= ~2;
		last_dir_bits |= current_block->direction_bits & 2;
	}
#endif

    // The busy flag is set by the plan_get_current_block() call.
    // current_block->busy = true;
    // Initializes the trapezoid generator from the current block. Called whenever a new
    // block begins.
    deceleration_time = 0;
    // Set the nominal step loops to zero to indicate, that the timer value is not known yet.
    // That means, delay the initialization of nominal step rate and step loops until the steady
    // state is reached.
    step_loops_nominal = 0;
    acc_step_rate = uint16_t(current_block->initial_rate);
    acceleration_time = calc_timer(acc_step_rate, step_loops);

#ifdef LA_STOCK
    if (current_block->use_advance_lead) {
        target_adv_steps = current_block->max_adv_steps;
    }
    e_steps = 0;
    nextAdvanceISR = ADV_NEVER;
    LA_phase = -1;
#endif

    if (current_block->flag & BLOCK_FLAG_E_RESET) {
        count_position[E_AXIS] = 0;
    }

    if (current_block->flag & BLOCK_FLAG_DDA_LOWRES) {
      const int16_t value = -(current_block->step_event_count.lo >> 1);
      for (uint8_t axis = 0; axis < NUM_AXIS; axis++)
      {
        counter[axis].lo = value;
      }
#ifdef LA_STOCK
      e_extruding = current_block->steps[E_AXIS].lo != 0;
#endif
    } else {
      const int32_t value = -(current_block->step_event_count.wide >> 1);
      for (uint8_t axis = 0; axis < NUM_AXIS; axis++)
      {
        counter[axis].wide = value;
      }
#ifdef LA_STOCK
      e_extruding = current_block->steps[E_AXIS].wide != 0;
#endif
    }
    step_events_completed.wide = 0;
    // Set directions.
    out_bits = current_block->direction_bits;
    // Set the direction bits (X_AXIS=A_AXIS and Y_AXIS=B_AXIS for COREXY)
    if((out_bits & (1<<X_AXIS))!=0){
      WRITE_NC(X_DIR_PIN, INVERT_X_DIR);
      count_direction[X_AXIS]=-1;
    } else {
      WRITE_NC(X_DIR_PIN, !INVERT_X_DIR);
      count_direction[X_AXIS]=1;
    }
    if((out_bits & (1<<Y_AXIS))!=0){
      WRITE_NC(Y_DIR_PIN, INVERT_Y_DIR);
      count_direction[Y_AXIS]=-1;
    } else {
      WRITE_NC(Y_DIR_PIN, !INVERT_Y_DIR);
      count_direction[Y_AXIS]=1;
    }
    if ((out_bits & (1<<Z_AXIS)) != 0) {   // -direction
      WRITE_NC(Z_DIR_PIN,INVERT_Z_DIR);
      count_direction[Z_AXIS]=-1;
    } else { // +direction
      WRITE_NC(Z_DIR_PIN,!INVERT_Z_DIR);
      count_direction[Z_AXIS]=1;
    }
    if ((out_bits & (1 << E_AXIS)) != 0) { // -direction
#ifndef LA_STOCK
      WRITE(E0_DIR_PIN, INVERT_E0_DIR);
#endif /* LA_STOCK */
      count_direction[E_AXIS] = -1;
    } else { // +direction
#ifndef LA_STOCK
      WRITE(E0_DIR_PIN, !INVERT_E0_DIR);
#endif /* LA_STOCK */
      count_direction[E_AXIS] = 1;
    }
  }
  else {
      _NEXT_ISR(2000); // 1kHz.

#ifdef LA_STOCK
      // reset LA state when there's no block
      nextAdvanceISR = ADV_NEVER;
      e_steps = 0;

      // incrementally lose pressure to give a chance for
      // a new LA block to be scheduled and recover
      if(current_adv_steps)
          --current_adv_steps;
#endif
  }
  //WRITE_NC(LOGIC_ANALYZER_CH2, false);
}

// Check limit switches.
FORCE_INLINE void stepper_check_endstops()
{
  if(check_endstops)
  {
    uint8_t _endstop_hit = endstop_hit;
    uint8_t _endstop = endstop;
    uint8_t _old_endstop = old_endstop;
    #ifndef COREXY
    if ((out_bits & (1<<X_AXIS)) != 0) // stepping along -X axis
    #else
    if ((((out_bits & (1<<X_AXIS)) != 0)&&(out_bits & (1<<Y_AXIS)) != 0)) //-X occurs for -A and -B
    #endif
    {
      #if ( (defined(X_MIN_PIN) && (X_MIN_PIN > -1)) || defined(TMC2130_SG_HOMING) ) && !defined(DEBUG_DISABLE_XMINLIMIT)
      #ifdef TMC2130_SG_HOMING
        // Stall guard homing turned on
        SET_BIT_TO(_endstop, X_AXIS, (!READ(X_TMC2130_DIAG)));
      #else
        // Normal homing
        SET_BIT_TO(_endstop, X_AXIS, (READ(X_MIN_PIN) != X_MIN_ENDSTOP_INVERTING));
      #endif
        if((_endstop & _old_endstop & _BV(X_AXIS)) && (current_block->steps[X_AXIS].wide > 0)) {
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
          endstops_trigsteps[X_AXIS] = count_position[X_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
          _endstop_hit |= _BV(X_AXIS);
          step_events_completed.wide = current_block->step_event_count.wide;
        }
      #endif
    } else { // +direction
      #if ( (defined(X_MAX_PIN) && (X_MAX_PIN > -1)) || defined(TMC2130_SG_HOMING) ) && !defined(DEBUG_DISABLE_XMAXLIMIT)
        #ifdef TMC2130_SG_HOMING
        // Stall guard homing turned on
          SET_BIT_TO(_endstop, X_AXIS + 4, (!READ(X_TMC2130_DIAG)));
        #else
        // Normal homing
          SET_BIT_TO(_endstop, X_AXIS + 4, (READ(X_MAX_PIN) != X_MAX_ENDSTOP_INVERTING));
        #endif
        if((_endstop & _old_endstop & _BV(X_AXIS + 4)) && (current_block->steps[X_AXIS].wide > 0)){
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
          endstops_trigsteps[X_AXIS] = count_position[X_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
          _endstop_hit |= _BV(X_AXIS);
          step_events_completed.wide = current_block->step_event_count.wide;
        }
      #endif
    }

    #ifndef COREXY
    if ((out_bits & (1<<Y_AXIS)) != 0) // -direction
    #else
    if ((((out_bits & (1<<X_AXIS)) != 0)&&(out_bits & (1<<Y_AXIS)) == 0)) // -Y occurs for -A and +B
    #endif
    {
      #if ( (defined(Y_MIN_PIN) && (Y_MIN_PIN > -1)) || defined(TMC2130_SG_HOMING) ) && !defined(DEBUG_DISABLE_YMINLIMIT)
      #ifdef TMC2130_SG_HOMING
      // Stall guard homing turned on
        SET_BIT_TO(_endstop, Y_AXIS, (!READ(Y_TMC2130_DIAG)));
      #else
      // Normal homing
        SET_BIT_TO(_endstop, Y_AXIS, (READ(Y_MIN_PIN) != Y_MIN_ENDSTOP_INVERTING));
      #endif
        if((_endstop & _old_endstop & _BV(Y_AXIS)) && (current_block->steps[Y_AXIS].wide > 0)) {
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
          endstops_trigsteps[Y_AXIS] = count_position[Y_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
          _endstop_hit |= _BV(Y_AXIS);
          step_events_completed.wide = current_block->step_event_count.wide;
        }
      #endif
    } else { // +direction
      #if ( (defined(Y_MAX_PIN) && (Y_MAX_PIN > -1)) || defined(TMC2130_SG_HOMING) ) && !defined(DEBUG_DISABLE_YMAXLIMIT)
        #ifdef TMC2130_SG_HOMING
        // Stall guard homing turned on
          SET_BIT_TO(_endstop, Y_AXIS + 4, (!READ(Y_TMC2130_DIAG)));
        #else
        // Normal homing
          SET_BIT_TO(_endstop, Y_AXIS + 4, (READ(Y_MAX_PIN) != Y_MAX_ENDSTOP_INVERTING));
        #endif
        if((_endstop & _old_endstop & _BV(Y_AXIS + 4)) && (current_block->steps[Y_AXIS].wide > 0)){
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
          endstops_trigsteps[Y_AXIS] = count_position[Y_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
          _endstop_hit |= _BV(Y_AXIS);
          step_events_completed.wide = current_block->step_event_count.wide;
        }
      #endif
    }

    if ((out_bits & (1<<Z_AXIS)) != 0) // -direction
    {
      #if defined(Z_MIN_PIN) && (Z_MIN_PIN > -1) && !defined(DEBUG_DISABLE_ZMINLIMIT)
      if (! check_z_endstop) {
        #ifdef TMC2130_SG_HOMING
          // Stall guard homing turned on
#ifdef TMC2130_STEALTH_Z
          if ((tmc2130_mode == TMC2130_MODE_SILENT) && !(tmc2130_sg_homing_axes_mask & 0x04))
            SET_BIT_TO(_endstop, Z_AXIS, (READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING));
          else
#endif //TMC2130_STEALTH_Z
            SET_BIT_TO(_endstop, Z_AXIS, (READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING) || (!READ(Z_TMC2130_DIAG)));
        #else
          SET_BIT_TO(_endstop, Z_AXIS, (READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING));
        #endif //TMC2130_SG_HOMING
        if((_endstop & _old_endstop & _BV(Z_AXIS)) && (current_block->steps[Z_AXIS].wide > 0)) {
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
          endstops_trigsteps[Z_AXIS] = count_position[Z_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
          _endstop_hit |= _BV(Z_AXIS);
          step_events_completed.wide = current_block->step_event_count.wide;
        }
      }
      #endif
    } else { // +direction
      #if defined(Z_MAX_PIN) && (Z_MAX_PIN > -1) && !defined(DEBUG_DISABLE_ZMAXLIMIT)
        #ifdef TMC2130_SG_HOMING
        // Stall guard homing turned on
#ifdef TMC2130_STEALTH_Z
        if ((tmc2130_mode == TMC2130_MODE_SILENT) && !(tmc2130_sg_homing_axes_mask & 0x04))
          SET_BIT_TO(_endstop, Z_AXIS + 4, 0);
        else
#endif //TMC2130_STEALTH_Z
          SET_BIT_TO(_endstop, Z_AXIS + 4, (!READ(Z_TMC2130_DIAG)));
        #else
        SET_BIT_TO(_endstop, Z_AXIS + 4, (READ(Z_MAX_PIN) != Z_MAX_ENDSTOP_INVERTING));
        #endif //TMC2130_SG_HOMING
        if((_endstop & _old_endstop & _BV(Z_AXIS + 4)) && (current_block->steps[Z_AXIS].wide > 0)) {
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
          endstops_trigsteps[Z_AXIS] = count_position[Z_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
          _endstop_hit |= _BV(Z_AXIS);
          step_events_completed.wide = current_block->step_event_count.wide;
        }
      #endif
    }
    endstop = _endstop;
    old_endstop = _endstop; //apply current endstop state to the old endstop
    endstop_hit = _endstop_hit;
  }

  // Supporting stopping on a trigger of the Z-stop induction sensor, not only for the Z-minus movements.
  #if defined(Z_MIN_PIN) && (Z_MIN_PIN > -1) && !defined(DEBUG_DISABLE_ZMINLIMIT)
  if (check_z_endstop) {
      uint8_t _endstop_hit = endstop_hit;
      uint8_t _endstop = endstop;
      uint8_t _old_endstop = old_endstop;
      // Check the Z min end-stop no matter what.
      // Good for searching for the center of an induction target.
      #ifdef TMC2130_SG_HOMING
      // Stall guard homing turned on
#ifdef TMC2130_STEALTH_Z
      if ((tmc2130_mode == TMC2130_MODE_SILENT) && !(tmc2130_sg_homing_axes_mask & 0x04))
        SET_BIT_TO(_endstop, Z_AXIS, (READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING));
      else
#endif //TMC2130_STEALTH_Z
        SET_BIT_TO(_endstop, Z_AXIS, (READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING) || (!READ(Z_TMC2130_DIAG)));
      #else
      SET_BIT_TO(_endstop, Z_AXIS, (READ(Z_MIN_PIN) != Z_MIN_ENDSTOP_INVERTING));
      #endif //TMC2130_SG_HOMING
      if(_endstop & _old_endstop & _BV(Z_AXIS)) {
#ifdef VERBOSE_CHECK_HIT_ENDSTOPS
        endstops_trigsteps[Z_AXIS] = count_position[Z_AXIS];
#endif //VERBOSE_CHECK_HIT_ENDSTOPS
        _endstop_hit |= _BV(Z_AXIS);
        step_events_completed.wide = current_block->step_event_count.wide;
      }
      endstop = _endstop;
      old_endstop = _endstop; //apply current endstop state to the old endstop
      endstop_hit = _endstop_hit;
  }
  #endif
}


FORCE_INLINE void stepper_tick_lowres()
{
  // Issue 129: keep this loop on the globals. Holding the block, the counters and per-axis step counts in
  // locals made the interrupt save all 32 registers (26 now), 40 cycles more on every call; it gained only
  // on step_loops > 1. ci/sim_tests.py checks the register saves.
  for (uint8_t i=0; i < step_loops; ++ i) { // Take multiple steps per interrupt (For high speed moves)
    if (MSerial.rxPending()) MSerial.checkRx(); // Check for serial chars.
    // Step in X axis
    counter[X_AXIS].lo += current_block->steps[X_AXIS].lo;
    if (counter[X_AXIS].lo > 0) {
      STEP_NC_HI(X_AXIS);
#ifdef DEBUG_XSTEP_DUP_PIN
      STEP_NC_HI(X_DUP_AXIS);
#endif //DEBUG_XSTEP_DUP_PIN
      counter[X_AXIS].lo -= current_block->step_event_count.lo;
      count_position[X_AXIS]+=count_direction[X_AXIS];
      FTS_HC_TRACK(X_AXIS);
      STEP_NC_LO(X_AXIS);
#ifdef DEBUG_XSTEP_DUP_PIN
      STEP_NC_LO(X_DUP_AXIS);
#endif //DEBUG_XSTEP_DUP_PIN
    }
    // Step in Y axis
    counter[Y_AXIS].lo += current_block->steps[Y_AXIS].lo;
    if (counter[Y_AXIS].lo > 0) {
      STEP_NC_HI(Y_AXIS);
#ifdef DEBUG_YSTEP_DUP_PIN
      STEP_NC_HI(Y_DUP_AXIS);
#endif //DEBUG_YSTEP_DUP_PIN
      counter[Y_AXIS].lo -= current_block->step_event_count.lo;
      count_position[Y_AXIS]+=count_direction[Y_AXIS];
      FTS_HC_TRACK(Y_AXIS);
      STEP_NC_LO(Y_AXIS);
#ifdef DEBUG_YSTEP_DUP_PIN
      STEP_NC_LO(Y_DUP_AXIS);
#endif //DEBUG_YSTEP_DUP_PIN
    }
    // Step in Z axis
    counter[Z_AXIS].lo += current_block->steps[Z_AXIS].lo;
    if (counter[Z_AXIS].lo > 0) {
      STEP_NC_HI(Z_AXIS);
      counter[Z_AXIS].lo -= current_block->step_event_count.lo;
      count_position[Z_AXIS]+=count_direction[Z_AXIS];
      FTS_HC_TRACK_Z();
      STEP_NC_LO(Z_AXIS);
    }
    // Step in E axis
    counter[E_AXIS].lo += current_block->steps[E_AXIS].lo;
    if (counter[E_AXIS].lo > 0) {
#ifndef LA_STOCK
      STEP_NC_HI(E_AXIS);
#endif /* LA_STOCK */
      counter[E_AXIS].lo -= current_block->step_event_count.lo;
      count_position[E_AXIS] += count_direction[E_AXIS];
#ifdef LA_STOCK
      e_steps += count_direction[E_AXIS];
#else
#if defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
      fsensor.stStep(count_direction[E_AXIS] < 0);
#endif //defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
      STEP_NC_LO(E_AXIS);
#endif
    }
    if(++ step_events_completed.lo >= current_block->step_event_count.lo)
      break;
  }
}

FORCE_INLINE void stepper_tick_highres()
{
  for (uint8_t i=0; i < step_loops; ++ i) { // Take multiple steps per interrupt (For high speed moves)
    MSerial.checkRx(); // Check for serial chars.
    // Step in X axis
    counter[X_AXIS].wide += current_block->steps[X_AXIS].wide;
    if (counter[X_AXIS].wide > 0) {
      STEP_NC_HI(X_AXIS);
#ifdef DEBUG_XSTEP_DUP_PIN
      STEP_NC_HI(X_DUP_AXIS);
#endif //DEBUG_XSTEP_DUP_PIN
      counter[X_AXIS].wide -= current_block->step_event_count.wide;
      count_position[X_AXIS]+=count_direction[X_AXIS];
      FTS_HC_TRACK(X_AXIS);
      STEP_NC_LO(X_AXIS);
#ifdef DEBUG_XSTEP_DUP_PIN
      STEP_NC_LO(X_DUP_AXIS);
#endif //DEBUG_XSTEP_DUP_PIN
    }
    // Step in Y axis
    counter[Y_AXIS].wide += current_block->steps[Y_AXIS].wide;
    if (counter[Y_AXIS].wide > 0) {
      STEP_NC_HI(Y_AXIS);
#ifdef DEBUG_YSTEP_DUP_PIN
      STEP_NC_HI(Y_DUP_AXIS);
#endif //DEBUG_YSTEP_DUP_PIN
      counter[Y_AXIS].wide -= current_block->step_event_count.wide;
      count_position[Y_AXIS]+=count_direction[Y_AXIS];
      FTS_HC_TRACK(Y_AXIS);
      STEP_NC_LO(Y_AXIS);
#ifdef DEBUG_YSTEP_DUP_PIN
      STEP_NC_LO(Y_DUP_AXIS);
#endif //DEBUG_YSTEP_DUP_PIN
    }
    // Step in Z axis
    counter[Z_AXIS].wide += current_block->steps[Z_AXIS].wide;
    if (counter[Z_AXIS].wide > 0) {
      STEP_NC_HI(Z_AXIS);
      counter[Z_AXIS].wide -= current_block->step_event_count.wide;
      count_position[Z_AXIS]+=count_direction[Z_AXIS];
      FTS_HC_TRACK_Z();
      STEP_NC_LO(Z_AXIS);
    }
    // Step in E axis
    counter[E_AXIS].wide += current_block->steps[E_AXIS].wide;
    if (counter[E_AXIS].wide > 0) {
#ifndef LA_STOCK
      STEP_NC_HI(E_AXIS);
#endif /* LA_STOCK */
      counter[E_AXIS].wide -= current_block->step_event_count.wide;
      count_position[E_AXIS] += count_direction[E_AXIS];
#ifdef LA_STOCK
      e_steps += count_direction[E_AXIS];
#else
#if defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
      fsensor.stStep(count_direction[E_AXIS] < 0);
#endif //defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
      STEP_NC_LO(E_AXIS);
#endif
    }
    if(++ step_events_completed.wide >= current_block->step_event_count.wide)
      break;
  }
}


#ifdef LA_STOCK
// @wavexx: fast uint16_t division for small dividends<5
//          q/3 based on "Hacker's delight" formula
FORCE_INLINE uint16_t fastdiv(uint16_t q, uint8_t d)
{
    if(d != 3) return q >> (d / 2);
    else return ((uint32_t)0xAAAB * q) >> 17;
}

FORCE_INLINE void advance_spread(uint16_t timer)
{
    eISR_Err += timer;

    uint8_t ticks = 0;
    while(eISR_Err >= current_block->advance_rate)
    {
        ++ticks;
        eISR_Err -= current_block->advance_rate;
    }
    if(!ticks)
    {
        eISR_Rate = timer;
        nextAdvanceISR = timer;
        return;
    }

    if (ticks <= 3)
        eISR_Rate = fastdiv(timer, ticks + 1);
    else
    {
        // >4 ticks are still possible on slow moves
        eISR_Rate = timer / (ticks + 1);
    }

    nextAdvanceISR = eISR_Rate;
}
#endif


FORCE_INLINE void isr() {
  //WRITE_NC(LOGIC_ANALYZER_CH0, true);

	//if (UVLO) uvlo();
  // If there is no current block, attempt to pop one from the buffer
  if (current_block == NULL)
    stepper_next_block();

  if (current_block != NULL)
  {
    stepper_check_endstops();
    if (current_block->flag & BLOCK_FLAG_DDA_LOWRES)
      stepper_tick_lowres();
    else
      stepper_tick_highres();


#ifdef LA_STOCK
    if (e_steps) WRITE_NC(E0_DIR_PIN, e_steps < 0? INVERT_E0_DIR: !INVERT_E0_DIR);
    uint8_t la_state = 0;
#endif

    // Calculate new timer value
    // 13.38-14.63us for steady state,
    // 25.12us for acceleration / deceleration.
    {
      //WRITE_NC(LOGIC_ANALYZER_CH1, true);
      if (step_events_completed.wide <= current_block->accelerate_until) {
        // v = t * a   ->   acc_step_rate = acceleration_time * current_block->acceleration_rate
        acc_step_rate = MUL24x24R24(acceleration_time, current_block->acceleration_rate);
        acc_step_rate += uint16_t(current_block->initial_rate);
        // upper limit
        if(acc_step_rate > uint16_t(current_block->nominal_rate))
          acc_step_rate = current_block->nominal_rate;
        // step_rate to timer interval
        uint16_t timer = calc_timer(acc_step_rate, step_loops);
        _NEXT_ISR(timer);
        acceleration_time += timer;
#ifdef LA_STOCK
        if (current_block->use_advance_lead) {
            if (step_events_completed.wide <= (unsigned long int)step_loops) {
                la_state = ADV_INIT | ADV_ACC_VARY;
                if (e_extruding && current_adv_steps > target_adv_steps)
                    target_adv_steps = current_adv_steps;
            }
        }
#endif
      }
      else if (step_events_completed.wide > current_block->decelerate_after) {
        uint16_t step_rate = MUL24x24R24(deceleration_time, current_block->acceleration_rate);

        if (step_rate > acc_step_rate) { // Check step_rate stays positive
            step_rate = uint16_t(current_block->final_rate);
        }
        else {
            step_rate = acc_step_rate - step_rate; // Decelerate from acceleration end point.

            // lower limit
            if (step_rate < uint16_t(current_block->final_rate))
                step_rate = uint16_t(current_block->final_rate);
        }

        // Step_rate to timer interval.
        uint16_t timer = calc_timer(step_rate, step_loops);
        _NEXT_ISR(timer);
        deceleration_time += timer;

#ifdef LA_STOCK
        if (current_block->use_advance_lead) {
            if (step_events_completed.wide <= current_block->decelerate_after + step_loops) {
                target_adv_steps = current_block->final_adv_steps;
                la_state = ADV_INIT | ADV_ACC_VARY;
                if (e_extruding && current_adv_steps < target_adv_steps)
                    target_adv_steps = current_adv_steps;
            }
        }
#endif
      }
      else {
        if (! step_loops_nominal) {
          // Calculation of the steady state timer rate has been delayed to the 1st tick of the steady state to lower
          // the initial interrupt blocking.
          OCR1A_nominal = calc_timer(uint16_t(current_block->nominal_rate), step_loops);
          step_loops_nominal = step_loops;

#ifdef LA_STOCK
          if(current_block->use_advance_lead) {
              // Due to E-jerk, there can be discontinuities in pressure state where an
              // acceleration or deceleration can be skipped or joined with the previous block.
              // If LA was not previously active, re-check the pressure level
              la_state = ADV_INIT;
              if (e_extruding)
                  target_adv_steps = current_adv_steps;
          }
#endif
        }
        _NEXT_ISR(OCR1A_nominal);
      }
      //WRITE_NC(LOGIC_ANALYZER_CH1, false);
    }

#ifdef LA_STOCK
    // avoid multiple instances or function calls to advance_spread
    if (la_state & ADV_INIT) {
        LA_phase = -1;

        if (current_adv_steps == target_adv_steps) {
            // nothing to be done in this phase, cancel any pending eisr
            la_state = 0;
            nextAdvanceISR = ADV_NEVER;
        }
        else {
            // reset error and iterations per loop for this phase
            eISR_Err = current_block->advance_rate;
            e_step_loops = current_block->advance_step_loops;

            if ((la_state & ADV_ACC_VARY) && e_extruding && (current_adv_steps > target_adv_steps)) {
                // LA could reverse the direction of extrusion in this phase
                eISR_Err += current_block->advance_rate;
                LA_phase = 0;
            }
        }
    }
    if (la_state & ADV_INIT || nextAdvanceISR != ADV_NEVER) {
        // update timers & phase for the next iteration
        advance_spread(main_Rate);
        if (LA_phase >= 0) {
            if (step_loops == e_step_loops)
                LA_phase = (current_block->advance_rate < main_Rate);
            else {
                // avoid overflow through division. warning: we need to _guarantee_ step_loops
                // and e_step_loops are <= 4 due to fastdiv's limit
                auto adv_rate_n = fastdiv(current_block->advance_rate, step_loops);
                auto main_rate_n = fastdiv(main_Rate, e_step_loops);
                LA_phase = (adv_rate_n < main_rate_n);
            }
        }
    }

    // Check for serial chars. This executes roughtly inbetween 50-60% of the total runtime of the
    // entire isr, making this spot a much better choice than checking during esteps
    MSerial.checkRx();
#endif

    // If current block is finished, reset pointer
    if (step_events_completed.wide >= current_block->step_event_count.wide) {
      current_block = NULL;
      plan_discard_current_block();
    }
  }

#ifdef TMC2130
	tmc2130_st_isr();
#endif //TMC2130

  //WRITE_NC(LOGIC_ANALYZER_CH0, false);
}
#endif //!FTS_NO_STOCK

#ifdef LA_STOCK
// Timer interrupt for E. e_steps is set in the main routine.

FORCE_INLINE void advance_isr() {
    if (current_adv_steps > target_adv_steps) {
        // decompression
        if (e_step_loops != 1) {
            uint16_t d_steps = current_adv_steps - target_adv_steps;
            if (d_steps < e_step_loops)
                e_step_loops = d_steps;
        }
        e_steps -= e_step_loops;
        if (e_steps) WRITE_NC(E0_DIR_PIN, e_steps < 0? INVERT_E0_DIR: !INVERT_E0_DIR);
        current_adv_steps -= e_step_loops;
    }
    else if (current_adv_steps < target_adv_steps) {
        // compression
        if (e_step_loops != 1) {
            uint16_t d_steps = target_adv_steps - current_adv_steps;
            if (d_steps < e_step_loops)
                e_step_loops = d_steps;
        }
        e_steps += e_step_loops;
        if (e_steps) WRITE_NC(E0_DIR_PIN, e_steps < 0? INVERT_E0_DIR: !INVERT_E0_DIR);
        current_adv_steps += e_step_loops;
    }

    if (current_adv_steps == target_adv_steps) {
        // advance steps completed
        nextAdvanceISR = ADV_NEVER;
    }
    else {
        // schedule another tick
        nextAdvanceISR = eISR_Rate;
    }
}

FORCE_INLINE void advance_isr_scheduler() {
    // Integrate the final timer value, accounting for scheduling adjustments
    if(nextAdvanceISR && nextAdvanceISR != ADV_NEVER)
    {
        if(nextAdvanceISR > OCR1A)
            nextAdvanceISR -= OCR1A;
        else
            nextAdvanceISR = 0;
    }
    if(nextMainISR > OCR1A)
        nextMainISR -= OCR1A;
    else
        nextMainISR = 0;

    // Run main stepping ISR if flagged
    if (!nextMainISR)
    {
#ifdef LA_DEBUG_LOGIC
        WRITE_NC(LOGIC_ANALYZER_CH0, true);
#endif
        isr();
#ifdef LA_DEBUG_LOGIC
        WRITE_NC(LOGIC_ANALYZER_CH0, false);
#endif
    }

    // Run the next advance isr if triggered
    bool eisr = !nextAdvanceISR;
    if (eisr)
    {
#ifdef LA_DEBUG_LOGIC
        WRITE_NC(LOGIC_ANALYZER_CH1, true);
#endif
        advance_isr();
#ifdef LA_DEBUG_LOGIC
        WRITE_NC(LOGIC_ANALYZER_CH1, false);
#endif
    }

    // Tick E steps if any
    if (e_steps && (LA_phase < 0 || LA_phase == eisr)) {
        uint8_t max_ticks = (eisr? e_step_loops: step_loops);
        max_ticks = min(abs(e_steps), max_ticks);
        bool rev = (e_steps < 0);
        do
        {
            STEP_NC_HI(E_AXIS);
            e_steps += (rev? 1: -1);
            STEP_NC_LO(E_AXIS);
#if defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
            fsensor.stStep(rev);
#endif //defined(FILAMENT_SENSOR) && (FILAMENT_SENSOR_TYPE == FSENSOR_PAT9125)
        }
        while(--max_ticks);
    }

    // Schedule the next closest tick, ignoring advance if scheduled too
    // soon in order to avoid skewing the regular stepper acceleration
    if (nextAdvanceISR != ADV_NEVER && (nextAdvanceISR + 40) < nextMainISR)
        OCR1A = nextAdvanceISR;
    else
        OCR1A = nextMainISR;
}
#endif // LA_STOCK

void st_init()
{
#ifdef TMC2130
	tmc2130_init(TMCInitParams(false, FarmOrUserECool()));
#else
  st_current_init(); //Initialize Digipot Motor Current
  microstep_init(); //Initialize Microstepping Pins
#endif //TMC2130

  //Initialize Dir Pins
  #if defined(X_DIR_PIN) && X_DIR_PIN > -1
    SET_OUTPUT(X_DIR_PIN);
  #endif
  #if defined(X2_DIR_PIN) && X2_DIR_PIN > -1
    SET_OUTPUT(X2_DIR_PIN);
  #endif
  #if defined(Y_DIR_PIN) && Y_DIR_PIN > -1
    SET_OUTPUT(Y_DIR_PIN);
  #endif
  #if defined(Z_DIR_PIN) && Z_DIR_PIN > -1
    SET_OUTPUT(Z_DIR_PIN);
  #endif
  #if defined(E0_DIR_PIN) && E0_DIR_PIN > -1
    SET_OUTPUT(E0_DIR_PIN);
  #endif

  //Initialize Enable Pins - steppers default to disabled.

  #if defined(X_ENABLE_PIN) && X_ENABLE_PIN > -1
    SET_OUTPUT(X_ENABLE_PIN);
    if(!X_ENABLE_ON) WRITE(X_ENABLE_PIN,HIGH);
  #endif
  #if defined(X2_ENABLE_PIN) && X2_ENABLE_PIN > -1
    SET_OUTPUT(X2_ENABLE_PIN);
    if(!X_ENABLE_ON) WRITE(X2_ENABLE_PIN,HIGH);
  #endif
  #if defined(Y_ENABLE_PIN) && Y_ENABLE_PIN > -1
    SET_OUTPUT(Y_ENABLE_PIN);
    if(!Y_ENABLE_ON) WRITE(Y_ENABLE_PIN,HIGH);
  #endif
  #if defined(Z_ENABLE_PIN) && Z_ENABLE_PIN > -1
    SET_OUTPUT(Z_ENABLE_PIN);
    if(!Z_ENABLE_ON) WRITE(Z_ENABLE_PIN,HIGH);
  #endif
  #if defined(E0_ENABLE_PIN) && (E0_ENABLE_PIN > -1)
    SET_OUTPUT(E0_ENABLE_PIN);
    if(!E_ENABLE_ON) WRITE(E0_ENABLE_PIN,HIGH);
  #endif

  //endstops and pullups
  #if defined(X_MIN_PIN) && X_MIN_PIN > -1
    SET_INPUT(X_MIN_PIN);
    #ifdef ENDSTOPPULLUP_XMIN
      WRITE(X_MIN_PIN,HIGH);
    #endif
  #endif

  #if defined(Y_MIN_PIN) && Y_MIN_PIN > -1
    SET_INPUT(Y_MIN_PIN);
    #ifdef ENDSTOPPULLUP_YMIN
      WRITE(Y_MIN_PIN,HIGH);
    #endif
  #endif

  #if defined(Z_MIN_PIN) && Z_MIN_PIN > -1
    SET_INPUT(Z_MIN_PIN);
    #ifdef ENDSTOPPULLUP_ZMIN
      WRITE(Z_MIN_PIN,HIGH);
    #endif
  #endif

  #if defined(X_MAX_PIN) && X_MAX_PIN > -1
    SET_INPUT(X_MAX_PIN);
    #ifdef ENDSTOPPULLUP_XMAX
      WRITE(X_MAX_PIN,HIGH);
    #endif
  #endif

  #if defined(Y_MAX_PIN) && Y_MAX_PIN > -1
    SET_INPUT(Y_MAX_PIN);
    #ifdef ENDSTOPPULLUP_YMAX
      WRITE(Y_MAX_PIN,HIGH);
    #endif
  #endif

  #if defined(Z_MAX_PIN) && Z_MAX_PIN > -1
    SET_INPUT(Z_MAX_PIN);
    #ifdef ENDSTOPPULLUP_ZMAX
      WRITE(Z_MAX_PIN,HIGH);
    #endif
  #endif

  #if (defined(FANCHECK) && defined(TACH_0) && (TACH_0 > -1))
	SET_INPUT(TACH_0);
    #ifdef TACH0PULLUP
	  WRITE(TACH_0, HIGH);
    #endif
  #endif


  //Initialize Step Pins
#if defined(X_STEP_PIN) && (X_STEP_PIN > -1)
    SET_OUTPUT(X_STEP_PIN);
    WRITE(X_STEP_PIN,INVERT_X_STEP_PIN);
#ifdef DEBUG_XSTEP_DUP_PIN
    SET_OUTPUT(DEBUG_XSTEP_DUP_PIN);
    WRITE(DEBUG_XSTEP_DUP_PIN,INVERT_X_STEP_PIN);
#endif //DEBUG_XSTEP_DUP_PIN
    disable_x();
  #endif
  #if defined(X2_STEP_PIN) && (X2_STEP_PIN > -1)
    SET_OUTPUT(X2_STEP_PIN);
    WRITE(X2_STEP_PIN,INVERT_X_STEP_PIN);
    disable_x();
  #endif
  #if defined(Y_STEP_PIN) && (Y_STEP_PIN > -1)
    SET_OUTPUT(Y_STEP_PIN);
    WRITE(Y_STEP_PIN,INVERT_Y_STEP_PIN);
#ifdef DEBUG_YSTEP_DUP_PIN
    SET_OUTPUT(DEBUG_YSTEP_DUP_PIN);
    WRITE(DEBUG_YSTEP_DUP_PIN,INVERT_Y_STEP_PIN);
#endif //DEBUG_YSTEP_DUP_PIN
    disable_y();
  #endif
  #if defined(Z_STEP_PIN) && (Z_STEP_PIN > -1)
    SET_OUTPUT(Z_STEP_PIN);
    WRITE(Z_STEP_PIN,INVERT_Z_STEP_PIN);
    #ifdef PSU_Delta
      init_force_z();
    #endif // PSU_Delta
    disable_z();
  #endif
  #if defined(E0_STEP_PIN) && (E0_STEP_PIN > -1)
    SET_OUTPUT(E0_STEP_PIN);
    WRITE(E0_STEP_PIN,INVERT_E_STEP_PIN);
    disable_e0();
  #endif

  // waveform generation = 0100 = CTC
  TCCR1B &= ~(1<<WGM13);
  TCCR1B |=  (1<<WGM12);
  TCCR1A &= ~(1<<WGM11);
  TCCR1A &= ~(1<<WGM10);

  // output mode = 00 (disconnected)
  TCCR1A &= ~(3<<COM1A0);
  TCCR1A &= ~(3<<COM1B0);

  // Set the timer pre-scaler
  // Generally we use a divider of 8, resulting in a 2MHz timer
  // frequency on a 16MHz MCU. If you are going to change this, be
  // sure to regenerate speed_lookuptable.h with
  // create_speed_lookuptable.py
  TCCR1B = (TCCR1B & ~(0x07<<CS10)) | (2<<CS10);

  // Plan the first interrupt after 8ms from now.
  OCR1A = 0x4000;
  TCNT1 = 0;

#ifdef FTS_STEPPER
  // Compare C is the step interrupt of the time-sliced path, compare B its tick boundary.
  // Both sit right after the timer wraps; B is only enabled when a tick is used up.
  OCR1C = 0;
  OCR1B = 20;
  fts_init();
  fts_mode = 0;
#ifdef FTS_NO_STOCK
  CRITICAL_SECTION_START;
  st_fts_takeover(); // Timer1 is this path's from the start
  CRITICAL_SECTION_END;
#endif
#endif

#ifdef LA_STOCK
#ifdef LA_DEBUG_LOGIC
  LOGIC_ANALYZER_CH0_ENABLE;
  LOGIC_ANALYZER_CH1_ENABLE;
  WRITE_NC(LOGIC_ANALYZER_CH0, false);
  WRITE_NC(LOGIC_ANALYZER_CH1, false);
#endif

  // Initialize state for the linear advance scheduler
  nextMainISR = 0;
  nextAdvanceISR = ADV_NEVER;
  main_Rate = ADV_NEVER;
  current_adv_steps = 0;
#endif

  enable_endstops(true); // Start with endstops active. After homing they can be disabled

  ENABLE_STEPPER_DRIVER_INTERRUPT();
  sei();
}


void st_reset_timer()
{
#ifdef FTS_STEPPER
  if (fts_mode) {
#if defined(FTS_FINE)
    // The timer runs free: put the next events just ahead of it again.
    fts_fine_resync();
#elif defined(FTS_EVENT)
    // The timer runs free: whatever is overdue moves later as a whole (no burst).
    CRITICAL_SECTION_START;
    fts_ev_resync();
    CRITICAL_SECTION_END;
#else
    // The time-sliced path keeps its own period; just start a fresh one.
    TCNT1 = 0;
#endif
    return;
  }
#endif
  // Clear a possible pending interrupt on OCR1A overflow.
  TIFR1 |= 1 << OCF1A;
  // Reset the counter.
  TCNT1 = 0;
  // Wake up after 1ms from now.
  OCR1A = 2000;

#ifdef LA_STOCK
  nextMainISR = 0;
  if(nextAdvanceISR && nextAdvanceISR != ADV_NEVER)
      nextAdvanceISR = 0;
#endif
}


// Block until all buffered steps are executed
void st_synchronize()
{
#ifdef FTS_STEPPER
	// An empty planner is not enough: steps may still be in the shaper's delay line.
	while(blocks_queued() || st_fts_busy())
#else
	while(blocks_queued())
#endif
	{
#ifdef TMC2130
		manage_heater();
		// Vojtech: Don't disable motors inside the planner!
		if (!tmc2130_update_sg())
		{
			manage_inactivity(true);
			lcd_update(0);
		}
#else //TMC2130
		// Vojtech: Don't disable motors inside the planner!
		delay_keep_alive(0);
#endif //TMC2130
	}
}

void st_set_position(const long *pos)
{
  CRITICAL_SECTION_START;
  // Copy 4x4B.
  // This block locks the interrupts globally for 2.06 us,
  // which corresponds to a maximum repeat frequency of ~484kHz.
  // This blocking is safe in the context of a 10kHz stepper driver interrupt
  // or a 115200 Bd serial line receive interrupt, which will not trigger faster than 12kHz.
  memcpy((long *)count_position, pos, sizeof(count_position));
#ifdef FTS_STEPPER
  memcpy(fts_gen_position, pos, sizeof(fts_gen_position));
#endif
  CRITICAL_SECTION_END;
}

void st_set_e_position(const long &e)
{
  CRITICAL_SECTION_START;
#ifdef FTS_STEPPER
  if (fts_mode && fts_busy()) {
    // E steps are still on their way to the motor: the new value is for the position the
    // motor will have once they arrived.
    count_position[E_AXIS] += e - fts_gen_position[E_AXIS];
    fts_gen_position[E_AXIS] = e;
  } else
#endif
  count_position[E_AXIS] = e;
  CRITICAL_SECTION_END;
}

#ifdef FTS_STEPPER
// count_position is brought up to date once per tick; add the steps made since then.
static inline long st_fts_unfolded(uint8_t axis)
{
  // E without the pressure advance: the planner takes its position from here when a print is
  // stopped at once (planner_abort_hard(): pause, crash, power panic) and saved
  const long pa = (axis == E_AXIS) ? -(long)fts_pa_steps() : 0;
  if (!fts_mode) return pa;
#ifdef FTS_EVENT
  // a tick is counted when it is planned, 1-2 ms before its steps: take off what is still ahead
  return pa - (long)fts_ev_pending(axis);
#endif
  const uint8_t n = fts_dda.done[axis];
  return pa + ((fts_dda.dir & _BV(axis)) ? -(long)n : (long)n);
}
#endif

long st_get_position(uint8_t axis)
{
  long count_pos;
  CRITICAL_SECTION_START;
  count_pos = count_position[axis];
#ifdef FTS_STEPPER
  count_pos += st_fts_unfolded(axis);
#endif
  CRITICAL_SECTION_END;
  return count_pos;
}

void st_get_position_xy(long &x, long &y)
{
  CRITICAL_SECTION_START;
  x = count_position[X_AXIS];
  y = count_position[Y_AXIS];
#ifdef FTS_STEPPER
  x += st_fts_unfolded(X_AXIS);
  y += st_fts_unfolded(Y_AXIS);
#endif
  CRITICAL_SECTION_END;
}

float st_get_position_mm(uint8_t axis)
{
  float steper_position_in_steps = st_get_position(axis);
  return steper_position_in_steps / cs.axis_steps_per_mm[axis];
}


void quickStop()
{
  DISABLE_STEPPER_DRIVER_INTERRUPT();
  while (blocks_queued()) plan_discard_current_block();
  current_block = NULL;
#ifdef FTS_STEPPER
  // Drop the steps that are still in the pipeline. The motors stop where they are and
  // count_position stays exact.
#ifdef FTS_FINE
  {
    // steps already counted but not made yet: make them now
    CRITICAL_SECTION_START;
    if (fts_mode) fts_fine_drain();
    CRITICAL_SECTION_END;
  }
#endif
#ifdef FTS_EVENT
  {
    // steps already counted but not made: they are dropped, and taken off the position
    CRITICAL_SECTION_START;
    fts_ev_flush();
    CRITICAL_SECTION_END;
  }
#endif
  fts_flush();
#ifndef FTS_NO_STOCK
  fts_to_stock = 0;
#endif
#endif
#ifdef LA_STOCK
  nextAdvanceISR = ADV_NEVER;
  current_adv_steps = 0;
#endif
  st_reset_timer();
  ENABLE_STEPPER_DRIVER_INTERRUPT();
}

#ifdef FTS_STEPPER
//===========================================================================
//================== time-sliced stepper with input shaping =================
#if defined(TMC2130) && !defined(FTS_EVENT)
// Crash detection looks at the stall outputs once per tick (tmc2130_st_isr), but a stall output
// may last only one full step (1 ms on a 0.9 degree motor at 80 mm/s): the step interrupt
// latches them for it.
#if X_TMC2130_DIAG != 64 || Y_TMC2130_DIAG != 69
#error "st_fts_latch_stall expects the stall outputs on PK2 (X) and PK7 (Y) of the Einsy RAMBo"
#endif
static inline void st_fts_latch_stall()
{
  // one read of port K: 6 cycles when nothing stalls (low active)
  const uint8_t p = (uint8_t)~PINK & (_BV(2) | _BV(7));
  if (p) tmc2130_diag_latch |= ((p & _BV(2)) ? X_AXIS_MASK : 0) | ((p & _BV(7)) ? Y_AXIS_MASK : 0);
}
#else
static inline void st_fts_latch_stall() {}
#endif

//===========================================================================
// See fts_core.h for the pipeline. This part connects it to the planner and to Timer1:
//   TIMER1_COMPC  step interrupt, 16 kHz while moving and 1 kHz while idle
//   TIMER1_COMPB  tick boundary once per millisecond, then the producer with interrupts on
// TIMER1_COMPA stays the stock stepper interrupt. Only one of the two paths is enabled at a
// time (fts_mode), and they change over only while the motors stand still.

void st_isr_disable()
{
  TIMSK1 &= ~(_BV(OCIE1A) | _BV(OCIE1B) | _BV(OCIE1C));
}

void st_isr_enable()
{
  // Compare B is switched on by the step interrupt whenever a tick is used up.
  // Interrupts off: the step interrupt may change fts_mode between the test and the write.
  CRITICAL_SECTION_START;
#if defined(FTS_FINE)
  if (fts_mode) fts_fine_resync(); // no change while it runs on time
#elif defined(FTS_EVENT)
  if (fts_mode) {
    // compare B masks itself during its tick part (ev_in_b); a stop from inside that part leaves it
    // to the frame, which lets it in again at its return. A stop from the crash hook (after that
    // part) switches it on here, so a nested compare B may run under the crash handler.
    TIMSK1 |= _BV(OCIE1A) | _BV(OCIE1C) | (ev_in_b ? 0 : _BV(OCIE1B));
    fts_ev_resync();
  }
#else
  if (fts_mode) TIMSK1 |= _BV(OCIE1C);
#endif
  else TIMSK1 |= _BV(OCIE1A);
  CRITICAL_SECTION_END;
}

static bool fts_mbl_travel; // G80 is planning a travel move between two probe points

#ifdef FTS_HOMING
static bool fts_in_homeaxis; // homeaxis() is running

bool st_fts_block_allowed(bool)
{
  // Every block: homing, probing and the moves of a power panic run on this path too, and the stock
  // interrupt is not built. A move of X or Y with the Z end stop checked "no matter what"
  // (enable_z_endstop()) does not stop on the PINDA here: the X and Y step interrupts do not look at
  // it. Nothing on the MK3S plans one (its XYZ calibration steps the motors by itself, xyzcal.cpp).
  return true;
}

bool st_fts_block_direct()
{
  // Homing and probing moves need no shaping, and shaped each of them starts late and its end is
  // waited for a delay line (64 ms) longer. The travel of G80 between two probe points stays shaped.
  return check_endstops || check_z_endstop || homing_flag || fts_in_homeaxis || (mesh_bed_leveling_flag && !fts_mbl_travel);
}

bool st_fts_set_homing(bool on) { const bool was = fts_in_homeaxis; fts_in_homeaxis = on; return was; }

void st_fts_kick() { fts_ev_kick(); }
#else
bool st_fts_block_allowed()
{
  // Moves that have to stop on an endstop or on the PINDA need the stock interrupt, which
  // reacts within one step. Homing and bed levelling stay on it, except for the travel of G80
  // between two probe points (no endstop is checked then).
  return fts_on && !check_endstops && !check_z_endstop && !homing_flag && (!mesh_bed_leveling_flag || fts_mbl_travel);
}
#endif

void st_fts_set_mbl_travel(bool on) { fts_mbl_travel = on; }

void st_fts_after_isr_abort()
{
  // Only for a caller that never returns to the code it interrupted (uvlo_ ends in a reset).
  fts_producing = 0;
#ifdef FTS_EVENT
  ev_producing = 0; // (quickStop has done it already)
  TIMSK2 |= _BV(OCIE2B); // the soft PWM, if compare B had it masked
#endif
#ifdef FTS_HOMING
  // The few moves left (retract, Z lift, X park) stay on this path, without delay line, shaper and
  // pressure advance; the pipeline is empty after the quick stop. MK404: the handler ends 17 ms later
  // than with the stock interrupt.
  fts_direct_all();
#else
  // The few moves left (retract, Z lift, X park) go to the stock interrupt: no delay line,
  // so the handler gets to its EEPROM writes as soon as stock does.
  fts_on = false;
#endif
}

#ifdef BGCODE
void st_bg_lend(bg_lend_fn f)
{
  fts_bg_lend(f);
  f(fts_done, sizeof(fts_done), fts_done_head == fts_done_tail ? BG_IDLE : BG_SAVE);
  f(&fts_blk, sizeof(fts_blk), BG_SAVE);
#ifdef FTS_EVENT
  bool empty = true;
  for (uint8_t a = 0; a < 4; ++a) empty &= ev_qh[a] == ev_qt[a];
  f(ev_q, sizeof(ev_q), empty ? BG_IDLE : BG_SAVE);
  f(ev_act, sizeof(ev_act), BG_SAVE);
#endif
}
#endif
bool st_fts_busy()
{
#ifdef FTS_EVENT
  if (fts_mode) {
    CRITICAL_SECTION_START;
#ifdef FTS_HOMING
    // (a stop at an end stop is over once the rest of its move has been dropped)
    const bool b = fts_busy() || !fts_ev_idle() || ev_stop;
#else
    const bool b = fts_busy() || !fts_ev_idle();
#endif
    CRITICAL_SECTION_END;
    return b;
  }
  return false;
#else
  return fts_mode && fts_busy();
#endif
}

#ifdef FTS_HARMONICS
bool st_fts_set_harmonics(uint8_t axis, const int8_t *d, uint16_t from, uint16_t full, uint16_t max)
{
  for (uint8_t j = 0; j < 32; ++j) {
    const int8_t dd = d[j] - d[(j + 1) & 31];
    if (dd > FTS_HC_MAX_DD || dd < -FTS_HC_MAX_DD) return false;
  }
  st_synchronize();
  CRITICAL_SECTION_START;
  fts_hc_gate(axis, from, full, max);
  fts_hc_set(axis, d);
  CRITICAL_SECTION_END;
  return true;
}

uint8_t st_fts_hc_get_index(uint8_t axis) { return fts_hc_idx[axis]; }

void st_fts_hc_set_index(uint8_t axis, uint8_t idx)
{
  st_synchronize();
  CRITICAL_SECTION_START;
  fts_hc_idx[axis] = idx;
  fts_hc_rest();
  CRITICAL_SECTION_END;
}
#endif //FTS_HARMONICS

#ifdef FTS_EXCITE
bool st_fts_excite(uint8_t axis, uint16_t dphase, uint16_t amp)
{
  if (!fts_exciting()) {
    if (!amp) return true;
    st_synchronize();
  }
  bool ok = true;
  CRITICAL_SECTION_START;
  if (blocks_queued()) ok = false; // a move came in meanwhile: no test on top of it
  else {
    // The motors stand still with an empty planner: Timer1 can go over to the time-sliced
    // path here as it does in the stock interrupt.
    if (!fts_mode) st_fts_takeover();
    fts_excite(axis, dphase, amp);
  }
  CRITICAL_SECTION_END;
  return ok;
}

bool st_fts_exciting() { return fts_exciting(); }
#endif //FTS_EXCITE

bool st_fts_set_shaper(uint8_t type_x, float freq_x, uint8_t type_y, float freq_y)
{
  fts_taps_t taps[FTS_NUM_AXIS];
  const bool ok = fts_compute_taps(type_x, freq_x, type_y, freq_y, 0.1f, taps);
  do {
    st_synchronize();
  } while (!fts_set_taps(taps));
  return ok;
}

#ifdef FTS_EXCITE
uint8_t st_fts_set_shaper_live(uint8_t type_x, float freq_x, uint8_t type_y, float freq_y)
{
  fts_taps_t taps[FTS_NUM_AXIS];
  if (!fts_compute_taps(type_x, freq_x, type_y, freq_y, 0.1f, taps)) return 2;
  return fts_set_taps_live(taps);
}
#endif

// Called by the stock interrupt when it meets a block for the time-sliced path, or from st_init()
// when the stock interrupt is not built (FTS_NO_STOCK).
static void st_fts_takeover()
{
  fts_mode = 1;
#ifndef FTS_NO_STOCK
  fts_to_stock = 0;
#endif
  // The stock path leaves the direction pins in any state: bring them in line.
  for (uint8_t axis = 0; axis < NUM_AXIS; ++axis)
    fts_hook_set_dir(axis, fts_dda.dir & _BV(axis));
#ifdef FTS_HARMONICS
  // The stock path moved the electrical index of X and Y, but not the sub-step phase.
  fts_hc_rest();
#endif //FTS_HARMONICS
#ifdef LA_STOCK
  current_adv_steps = 0;
#endif
#ifdef FTS_FINE
  // The timer runs free on this path: the DDA event and the timed steps work with absolute
  // timer values. (Compare A becomes the timed steps; the stock interrupt is masked.)
  TIMSK1 &= ~_BV(OCIE1A);
  TCCR1B &= ~(_BV(WGM13) | _BV(WGM12));
  fts_fine_head = fts_fine_tail = 0;
  fts_fine_dn[0] = fts_fine_dn[1] = 0;
  fts_fine_resync();
#elif defined(FTS_EVENT)
  // The timer runs free; compare A (shared: X steps now), B and C are this path's.
  TCCR1B &= ~(_BV(WGM13) | _BV(WGM12));
  fts_ev_start();
  TIMSK1 |= _BV(OCIE1A) | _BV(OCIE1B) | _BV(OCIE1C);
#else
  TIMSK1 = (TIMSK1 & ~_BV(OCIE1A)) | _BV(OCIE1C);
#endif
}

#ifdef FTS_EVENT
void st_fts_ev_report()
{
  // read and clear together: the interrupts update these
  CRITICAL_SECTION_START;
  const uint16_t late = fts_ev_late_steps, lb = fts_ev_late_max[0], lr = fts_ev_late_max[1];
  const uint8_t held = fts_ev_stat[0], shifts = fts_ev_stat[1], rs = fts_ev_stat[2];
  fts_ev_late_steps = 0; fts_ev_late_max[0] = fts_ev_late_max[1] = 0;
  fts_ev_stat[0] = fts_ev_stat[1] = fts_ev_stat[2] = 0;
  CRITICAL_SECTION_END;
  printf_P(XSTR("Event stepping: late steps %u, shifts %u (resync %u), held ticks %u, latest boundary %u us, resync %u us\n"),
           late, shifts, rs, held, lb / 2, lr / 2);
}

// After the producer (interrupts off, compare B masked): back to the stock interrupt once the
// next block wants it and nothing is left anywhere, the event queues included.
static void st_fts_ev_after_produce()
{
  st_fts_retire();
#ifndef FTS_NO_STOCK
  if (!fts_to_stock || fts_busy() || !fts_ev_idle()) return;
  fts_to_stock = 0;
  fts_mode = 0;
  ev_compb_on = 0; // the frame of compare B leaves it masked
  TIMSK1 &= ~(_BV(OCIE1B) | _BV(OCIE1C));
  TCCR1B |= _BV(WGM12); // back to CTC for the stock interrupt
  TIMSK1 |= _BV(OCIE1A);
  st_reset_timer();
#endif
}
#endif

extern "C" const fts_block_t *fts_hook_next_block(void)
{
  if (block_buffer_head == block_buffer_tail) return NULL;
#ifdef FTS_HOMING
  if (ev_stop) return NULL; // stopped at an end stop: no new block before the old move has been dropped
#endif
  block_t *b = &block_buffer[block_buffer_tail];
#ifndef FTS_NO_STOCK
  if (!(b->flag & BLOCK_FLAG_FTS)) {
    // Not ours. The stock interrupt takes over once the pipeline has run empty.
    fts_to_stock = 1;
    return NULL;
  }
#endif
#ifdef FTS_HOMING
  {
    // A move of Z alone from rest runs without Z's delay (fts_z_direct()). A block that moves another
    // axis then starts once Z has arrived: such a junction is a stop anyway (Z jerk).
    const bool z_only = !(b->steps[X_AXIS].wide | b->steps[Y_AXIS].wide | b->steps[E_AXIS].wide);
    // A homing or probing move of another axis (BLOCK_FLAG_FTS_DIRECT) runs with no axis delayed or
    // shaped (mode 3), as on the stock interrupt; the planner stops the motors between it and a
    // shaped block. A move of Z alone goes on in whatever mode is on.
    const uint8_t want = z_only ? 1 : (b->flag & BLOCK_FLAG_FTS_DIRECT) ? 3 : 0;
    // (After fts_direct_all(), mode 2, nothing is delayed and no block waits: power panic.)
    const uint8_t mode = fts_z_is_direct();
    if (!fts_busy()) fts_z_direct(want);
    else if (!z_only && mode != want && mode != 2) return NULL;
  }
#endif
#ifndef FTS_NO_STOCK
  fts_to_stock = 0;
#endif
  b->busy = true;
  current_block = b;

  // Interrupts go off here only for short pieces (at most 3 us), so that a timed step of
  // FTS_FINE is not held up (issue 71). fts_busy() and fts_gen_position change only in this
  // interrupt and in fts_flush(); a power panic that runs fts_flush() from here does not return.
  const bool from_rest = !fts_busy();
  if (from_rest) {
    // Starting from rest: the stock path or a position reset may have moved the counters.
    // Nothing steps while the pipeline is empty, so the axes can be copied one at a time.
    for (uint8_t axis = 0; axis < NUM_AXIS; ++axis) {
      CRITICAL_SECTION_START;
      fts_gen_position[axis] = count_position[axis];
      CRITICAL_SECTION_END;
    }
  }
  if (b->flag & BLOCK_FLAG_E_RESET) {
    // E counts from zero at the start of this block, which reaches the motor after the
    // steps that are still in the pipeline. count_position[E] (the tick boundary adds to it)
    // and fts_e_shift change together for a power panic (st_fts_resume_block); the operands
    // are loaded before the lock.
    const int32_t g = fts_gen_position[E_AXIS];
    const int32_t shift = fts_e_shift - g;
    CRITICAL_SECTION_START;
    count_position[E_AXIS] -= g;
    fts_e_shift = shift;
    fts_gen_position[E_AXIS] = 0;
    CRITICAL_SECTION_END;
  }
#ifndef FTS_EVENT
  if (from_rest) {
    // Code that steps the motors itself (xyzcal, D-codes) may have changed the direction pins,
    // and the tick boundary writes a pin only when the direction changes. (Event stepping sets
    // the pin with every tick.) Each pin is set to the direction the DDA steps that axis with
    // now, so steps still queued from the last block keep theirs; one axis at a time with
    // interrupts off (at most 62 cycles, 3.9 us), as a tick boundary that nests here may change it.
    for (uint8_t axis = 0; axis < NUM_AXIS; ++axis) {
      CRITICAL_SECTION_START;
      fts_hook_set_dir(axis, fts_dda.dir & _BV(axis));
      CRITICAL_SECTION_END;
    }
  }
#endif

  for (uint8_t axis = 0; axis < NUM_AXIS; ++axis)
    fts_blk.steps[axis] = b->steps[axis].wide;
  fts_blk.step_event_count = b->step_event_count.wide;
  fts_blk.direction_bits = b->direction_bits;
  // busy is set: the planner leaves the rates alone from here on (calculate_trapezoid_for_block()).
  planner_fts_trapezoid(b, &fts_blk.accelerate_until, &fts_blk.decelerate_after);
  fts_blk.nominal_rate = b->nominal_rate;
  fts_blk.initial_rate = b->initial_rate;
  fts_blk.final_rate = b->final_rate;
  fts_blk.acceleration_rate = b->acceleration_rate;
#ifdef LIN_ADVANCE
  // Linear advance becomes pressure advance in the generator (fts_core.h): same K, same blocks.
  fts_blk.pa = b->use_advance_lead;
  {
    // K can be changed by M900, the Tune menu and a power panic resume: take it over here,
    // where the next block starts. The conversion only runs when K has changed.
    static float k_last;
    // (a float: M900 and the menu write it from the main loop, which this interrupt preempts)
    float k;
    CRITICAL_SECTION_START;
    k = extruder_advance_K;
    CRITICAL_SECTION_END;
    if (k != k_last) {
      k_last = k;
      fts_set_pa(k >= 1.f ? 10000 : (k > 0.f ? (uint16_t)(k * 10000.f + 0.5f) : 0));
    }
  }
#else
  fts_blk.pa = 0;
#endif
  return &fts_blk;
}

extern "C" void fts_hook_block_done(void)
{
  const block_t *b = current_block;
  if (!b) return; // fts_flush from quickStop, which has emptied the planner already
  const uint8_t h = fts_done_head, next = (h + 1) & (FTS_DONE_Q - 1);
  if (next == fts_done_tail) fts_done_tail = (next + 1) & (FTS_DONE_Q - 1); // full
  fts_done_t *d = &fts_done[h];
  fts_resume_copy(d->r, b);
  d->e_frame = fts_e_shift;
  d->tick = fts_e_tick();
  // The entry and the planner's drop of the block are seen together, so that a power panic
  // (an interrupt) counts the block exactly once.
  CRITICAL_SECTION_START;
  fts_done_head = next;
  current_block = NULL;
  plan_discard_current_block();
  CRITICAL_SECTION_END;
}

// Forget the blocks whose E motion has been stepped. Interrupts off.
static void st_fts_retire()
{
  uint8_t i = fts_done_head;
  if (fts_busy()) { // (it is not while the stock interrupt runs)
    const uint8_t stepped = fts_ticks_stepped();
    i = fts_done_tail;
    while (i != fts_done_head && (int8_t)(fts_done[i].tick - stepped) <= 0) i = (i + 1) & (FTS_DONE_Q - 1);
  }
  fts_done_tail = i;
}

uint16_t st_fts_unstepped_sdlen()
{
  st_fts_retire();
  uint16_t n = 0;
  for (uint8_t i = fts_done_tail; i != fts_done_head; i = (i + 1) & (FTS_DONE_Q - 1)) n += fts_done[i].r.sdlen;
  return n;
}

int8_t st_fts_resume_obj()
{
  st_fts_retire();
  if (fts_done_tail != fts_done_head) return fts_done[fts_done_tail].r.co_obj;
  return current_block ? current_block->co_obj : -2;
}

static uint8_t st_pa_smooth = FTS_PA_HALF; // last M572 W half width, for the planner

bool st_fts_pa_smoothed() { return st_pa_smooth > 1; } // half width 1 = the plain speed (pa_window())

void st_fts_set_pa_smooth(uint8_t half)
{
  st_pa_smooth = half;
  CRITICAL_SECTION_START;
  fts_set_pa_half(half);
  CRITICAL_SECTION_END;
}

const block_resume_t *st_fts_resume_block()
{
  st_fts_retire();
  if (fts_done_tail == fts_done_head) {
    // The queue is empty: its head entry is free (a full queue keeps one entry free too).
    if (!current_block) return NULL;
    fts_resume_copy(fts_done[fts_done_head].r, current_block);
    return &fts_done[fts_done_head].r;
  }
  const fts_done_t *d = &fts_done[fts_done_tail];
  // The G92 E0 of a later block has been applied to count_position already: count E in the
  // frame of this one, as the print goes on from here.
  count_position[E_AXIS] -= fts_e_shift - d->e_frame;
  return &d->r;
}

void st_fts_add_sd_length(uint16_t sdlen)
{
  if (fts_done_head != fts_done_tail) fts_done[(uint8_t)(fts_done_head - 1) & (FTS_DONE_Q - 1)].r.sdlen += sdlen;
}

extern "C" void fts_hook_set_dir(uint8_t axis, uint8_t negative)
{
#ifdef FTS_EVENT
  // Only at the take-over: the ticks set their direction pins themselves. Port L is also
  // written by the step interrupts.
  count_direction[axis] = negative ? -1 : 1;
  CRITICAL_SECTION_START;
  switch (axis) {
  case X_AXIS: if (negative) WRITE_NC(X_DIR_PIN, INVERT_X_DIR); else WRITE_NC(X_DIR_PIN, !INVERT_X_DIR); break;
  case Y_AXIS: if (negative) WRITE_NC(Y_DIR_PIN, INVERT_Y_DIR); else WRITE_NC(Y_DIR_PIN, !INVERT_Y_DIR); break;
  case Z_AXIS: if (negative) WRITE_NC(Z_DIR_PIN, INVERT_Z_DIR); else WRITE_NC(Z_DIR_PIN, !INVERT_Z_DIR); break;
  default:     if (negative) WRITE_NC(E0_DIR_PIN, INVERT_E0_DIR); else WRITE_NC(E0_DIR_PIN, !INVERT_E0_DIR); break;
  }
  CRITICAL_SECTION_END;
  return;
#endif
#ifdef FTS_FINE
  count_direction[axis] = negative ? -1 : 1;
  // X and Y: the timed steps set their direction pins themselves. Z and E: port L is also
  // written by the timed steps (an interrupt), and the boundary runs with interrupts on.
  if (axis < 2) return;
  CRITICAL_SECTION_START;
  if (axis == Z_AXIS) { if (negative) WRITE_NC(Z_DIR_PIN, INVERT_Z_DIR); else WRITE_NC(Z_DIR_PIN, !INVERT_Z_DIR); }
  else { if (negative) WRITE_NC(E0_DIR_PIN, INVERT_E0_DIR); else WRITE_NC(E0_DIR_PIN, !INVERT_E0_DIR); }
  CRITICAL_SECTION_END;
  return;
#endif
  switch (axis) {
  case X_AXIS: if (negative) WRITE_NC(X_DIR_PIN, INVERT_X_DIR); else WRITE_NC(X_DIR_PIN, !INVERT_X_DIR); break;
  case Y_AXIS: if (negative) WRITE_NC(Y_DIR_PIN, INVERT_Y_DIR); else WRITE_NC(Y_DIR_PIN, !INVERT_Y_DIR); break;
  case Z_AXIS: if (negative) WRITE_NC(Z_DIR_PIN, INVERT_Z_DIR); else WRITE_NC(Z_DIR_PIN, !INVERT_Z_DIR); break;
  default:     if (negative) WRITE_NC(E0_DIR_PIN, INVERT_E0_DIR); else WRITE_NC(E0_DIR_PIN, !INVERT_E0_DIR); break;
  }
  count_direction[axis] = negative ? -1 : 1;
}

#if defined(FTS_EVENT)
// The interrupts of this path are in fts_event_avr.h (compare A shared with the stock
// interrupt: X steps; compare C: Y steps; compare B: tick boundary, Z / E, producer).
#elif defined(FTS_FINE)
// Shared vector: the timed steps of X and Y (assembler, fts_fine_avr.h) while the time-sliced
// path runs, the stock interrupt otherwise.
ISR(TIMER1_COMPA_vect, ISR_NAKED)
{
  asm volatile(
    FTS_FINE_COMPA_ENTRY
    "lds r24, fts_mode\n\t"
    "tst r24\n\t"
    "brne 8f\n\t"
    "pop r24\n\t"
    "out __SREG__, r24\n\t"
    "pop r24\n\t"
    "jmp __vector_fts_stock\n\t"
    "8:\n\t"
    FTS_FINE_COMPA_BODY);
}

// DDA event of the time-sliced path, one slot ahead of the timed steps it queues. Interrupts
// stay on, so that those steps are not held up by it.
ISR(TIMER1_COMPC_vect)
{
  FTS_FINE_HOLD();
  fts_fine_event_begin();
  sei();
  st_fts_latch_stall();
#ifdef DEBUG_STACK_MONITOR
  uint16_t sp = SPL + 256 * SPH;
  if (sp < SP_min) SP_min = sp;
#endif //DEBUG_STACK_MONITOR
  fts_fine_event_end(fts_fine_event()); // leaves interrupts disabled
  FTS_FINE_RELEASE();
}
#else
// Step interrupt of the time-sliced path: one DDA event. It is short (about 8 us), so the
// serial port does not have to be polled from here.
ISR(TIMER1_COMPC_vect)
{
#ifdef DEBUG_STACK_MONITOR
  uint16_t sp = SPL + 256 * SPH;
  if (sp < SP_min) SP_min = sp;
#endif //DEBUG_STACK_MONITOR
  st_fts_latch_stall();
  if (fts_dda_event()) {
    // Tick used up: run the boundary next. Its compare match is put just ahead of the
    // timer, so it comes right after this interrupt whether or not an older match is still
    // flagged. (Relying on the old flag alone costs a 62.5 us slot whenever it is missing,
    // which is always the case in simavr / MK404.)
    OCR1B = TCNT1 + 8;
    TIMSK1 |= _BV(OCIE1B);
  }
}

#endif //FTS_FINE

#ifndef FTS_EVENT
// Tick boundary, then the producer.
ISR(TIMER1_COMPB_vect)
{
  TIMSK1 &= ~_BV(OCIE1B);
  if (!fts_mode || fts_dda.sub) return; // not asked for by the step interrupt

#ifdef FTS_FINE
  // Load the next time slice into the DDA, with interrupts on: the DDA event stays masked
  // (it was masked at the end of the tick), the timed steps go on.
  {
    FTS_FINE_HOLD();
    sei();
    const uint8_t idle = fts_tick_boundary();
    cli();
    fts_fine_event_next(idle);
    FTS_FINE_RELEASE();
  }
#else
  // Load the next time slice into the DDA: 16 kHz while there is something to step, 1 kHz
  // otherwise.
  const uint8_t idle = fts_tick_boundary();
  OCR1A = idle ? 1999 : 124;
  if (TCNT1 >= OCR1A) TCNT1 = OCR1A - 1; // do not let the timer run past the new TOP
#endif

  if (fts_producing) return;
  fts_producing = 1;

#ifdef TMC2130
  // Crash detection, sampled once per tick. May abort the print (quickStop) and may come
  // back with interrupts enabled.
  tmc2130_st_isr();
  cli();
#endif //TMC2130

  // Fill the segment queue. This is the expensive part, so it runs with interrupts enabled
  // and the step interrupt preempts it.
  sei();
  while (fts_produce()) {}
  cli();
#ifdef FTS_FINE
  fts_fine_take_due_step();
#endif
  st_fts_retire();
  fts_producing = 0;

#ifdef FTS_FINE
  if (fts_to_stock && !fts_dda.sub && !fts_busy() && fts_fine_idle()) {
#else
  if (fts_to_stock && !fts_dda.sub && !fts_busy()) {
#endif
    // The next block is for the stock interrupt and everything has left the pipeline.
    fts_to_stock = 0;
    fts_mode = 0;
#ifdef FTS_FINE
    // (fts_fine_idle(): the timed steps have all been made)
    TIMSK1 &= ~(_BV(OCIE1A) | _BV(OCIE1B) | _BV(OCIE1C));
    TCCR1B |= _BV(WGM12); // back to CTC for the stock interrupt
#endif
    TIMSK1 = (TIMSK1 & ~(_BV(OCIE1B) | _BV(OCIE1C))) | _BV(OCIE1A);
    st_reset_timer();
  }
}
#endif //!FTS_EVENT
#endif //FTS_STEPPER

#ifdef BABYSTEPPING
void babystep(const uint8_t axis,const bool direction)
{
#if defined(FTS_STEPPER) && (defined(FTS_FINE) || defined(FTS_EVENT))
    // The timed steps of the time-sliced path write port L (the direction pins) from an interrupt.
    CRITICAL_SECTION_START;
#endif
    // MUST ONLY BE CALLED BY A ISR as stepper pins are manipulated directly.
    // note: when switching direction no delay is inserted at the end when the
    //       original is restored. We assume enough time passes as the function
    //       returns and the stepper is manipulated again (to avoid dead times)
    switch(axis)
    {
    case X_AXIS:
    {
        enable_x();
        uint8_t old_x_dir_pin = READ(X_DIR_PIN);
        uint8_t new_x_dir_pin = (INVERT_X_DIR)^direction;

        //setup new step
        if (new_x_dir_pin != old_x_dir_pin) {
            WRITE_NC(X_DIR_PIN, new_x_dir_pin);
            delayMicroseconds(STEPPER_SET_DIR_DELAY);
        }

        //perform step
        STEP_NC_HI(X_AXIS);
#ifdef DEBUG_XSTEP_DUP_PIN
        STEP_NC_HI(X_DUP_AXIS);
#endif
        STEPPER_MINIMUM_DELAY;
        STEP_NC_LO(X_AXIS);
#ifdef DEBUG_XSTEP_DUP_PIN
        STEP_NC_LO(X_DUP_AXIS);
#endif

        //get old pin state back.
        WRITE_NC(X_DIR_PIN, old_x_dir_pin);
    }
    break;

    case Y_AXIS:
    {
        enable_y();
        uint8_t old_y_dir_pin = READ(Y_DIR_PIN);
        uint8_t new_y_dir_pin = (INVERT_Y_DIR)^direction;

        //setup new step
        if (new_y_dir_pin != old_y_dir_pin) {
            WRITE_NC(Y_DIR_PIN, new_y_dir_pin);
            delayMicroseconds(STEPPER_SET_DIR_DELAY);
        }

        //perform step
        STEP_NC_HI(Y_AXIS);
#ifdef DEBUG_YSTEP_DUP_PIN
        STEP_NC_HI(Y_DUP_AXIS);
#endif
        STEPPER_MINIMUM_DELAY;
        STEP_NC_LO(Y_AXIS);
#ifdef DEBUG_YSTEP_DUP_PIN
        STEP_NC_LO(Y_DUP_AXIS);
#endif

        //get old pin state back.
        WRITE_NC(Y_DIR_PIN, old_y_dir_pin);
    }
    break;

    case Z_AXIS:
    {
        enable_z();
        uint8_t old_z_dir_pin = READ(Z_DIR_PIN);
        uint8_t new_z_dir_pin = (INVERT_Z_DIR)^direction^BABYSTEP_INVERT_Z;

        //setup new step
        if (new_z_dir_pin != old_z_dir_pin) {
            WRITE_NC(Z_DIR_PIN, new_z_dir_pin);
            delayMicroseconds(STEPPER_SET_DIR_DELAY);
        }

        //perform step
        STEP_NC_HI(Z_AXIS);
        STEPPER_MINIMUM_DELAY;
        STEP_NC_LO(Z_AXIS);
#if defined(FTS_STEPPER) && defined(FTS_HARMONICS) && defined(FTS_EVENT)
        // the electrical index of M594 Z follows the motor (the pin level of a + move is !INVERT_Z_DIR),
        // and the sub-step phase with it. The temperature interrupt that calls this is masked while
        // compare B works on the tick boundary.
        fts_hc_move_idx(Z_AXIS, new_z_dir_pin != INVERT_Z_DIR ? 1 : -1);
#endif

        //get old pin state back.
        if (new_z_dir_pin != old_z_dir_pin) {
            WRITE_NC(Z_DIR_PIN, old_z_dir_pin);
        }
    }
    break;

    default: break;
    }
#if defined(FTS_STEPPER) && (defined(FTS_FINE) || defined(FTS_EVENT))
    CRITICAL_SECTION_END;
#endif
}
#endif //BABYSTEPPING

#if defined(DIGIPOTSS_PIN) && DIGIPOTSS_PIN > -1
void digitalPotWrite(int address, int value) // From Arduino DigitalPotControl example
{
    digitalWrite(DIGIPOTSS_PIN,LOW); // take the SS pin low to select the chip
    SPI.transfer(address); //  send in the address and value via SPI:
    SPI.transfer(value);
    digitalWrite(DIGIPOTSS_PIN,HIGH); // take the SS pin high to de-select the chip:
    //_delay(10);
}
#endif

#ifndef TMC2130
void st_current_init() //Initialize Digipot Motor Current
{
#ifdef MOTOR_CURRENT_PWM_XY_PIN
  uint8_t SilentMode = eeprom_read_byte((uint8_t*)EEPROM_SILENT);
  SilentModeMenu = SilentMode;
    SET_OUTPUT(MOTOR_CURRENT_PWM_XY_PIN);
    SET_OUTPUT(MOTOR_CURRENT_PWM_Z_PIN);
    SET_OUTPUT(MOTOR_CURRENT_PWM_E_PIN);
    if((SilentMode == SILENT_MODE_OFF) || (farm_mode) ){

     motor_current_setting[0] = motor_current_setting_loud[0];
     motor_current_setting[1] = motor_current_setting_loud[1];
     motor_current_setting[2] = motor_current_setting_loud[2];

    }else{

     motor_current_setting[0] = motor_current_setting_silent[0];
     motor_current_setting[1] = motor_current_setting_silent[1];
     motor_current_setting[2] = motor_current_setting_silent[2];

    }
    st_current_set(0, motor_current_setting[0]);
    st_current_set(1, motor_current_setting[1]);
    st_current_set(2, motor_current_setting[2]);
    //Set timer5 to 31khz so the PWM of the motor power is as constant as possible. (removes a buzzing noise)
    TCCR5B = (TCCR5B & ~(_BV(CS50) | _BV(CS51) | _BV(CS52))) | _BV(CS50);
#endif
}

#ifdef MOTOR_CURRENT_PWM_XY_PIN
void st_current_set(uint8_t driver, int current)
{
  if (driver == 0) analogWrite(MOTOR_CURRENT_PWM_XY_PIN, (long)current * 255L / (long)MOTOR_CURRENT_PWM_RANGE);
  if (driver == 1) analogWrite(MOTOR_CURRENT_PWM_Z_PIN, (long)current * 255L / (long)MOTOR_CURRENT_PWM_RANGE);
  if (driver == 2) analogWrite(MOTOR_CURRENT_PWM_E_PIN, (long)current * 255L / (long)MOTOR_CURRENT_PWM_RANGE);
}
#else //MOTOR_CURRENT_PWM_XY_PIN
void st_current_set(uint8_t, int ){}
#endif //MOTOR_CURRENT_PWM_XY_PIN

void microstep_init()
{

  #if defined(E1_MS1_PIN) && E1_MS1_PIN > -1
  SET_OUTPUT(E1_MS1_PIN);
  SET_OUTPUT(E1_MS2_PIN);
  #endif

  #if defined(X_MS1_PIN) && X_MS1_PIN > -1
  const uint8_t microstep_modes[] = MICROSTEP_MODES;
  SET_OUTPUT(X_MS1_PIN);
  SET_OUTPUT(X_MS2_PIN);
  SET_OUTPUT(Y_MS1_PIN);
  SET_OUTPUT(Y_MS2_PIN);
  SET_OUTPUT(Z_MS1_PIN);
  SET_OUTPUT(Z_MS2_PIN);
  SET_OUTPUT(E0_MS1_PIN);
  SET_OUTPUT(E0_MS2_PIN);
  for(int i=0;i<=4;i++) microstep_mode(i,microstep_modes[i]);
  #endif
}

void microstep_ms(uint8_t driver, int8_t ms1, int8_t ms2)
{
  if(ms1 > -1) switch(driver)
  {
    case 0: WRITE( X_MS1_PIN,ms1); break;
    case 1: WRITE( Y_MS1_PIN,ms1); break;
    case 2: WRITE( Z_MS1_PIN,ms1); break;
    case 3: WRITE(E0_MS1_PIN,ms1); break;
    #if defined(E1_MS1_PIN) && E1_MS1_PIN > -1
    case 4: WRITE(E1_MS1_PIN,ms1); break;
    #endif
  }
  if(ms2 > -1) switch(driver)
  {
    case 0: WRITE( X_MS2_PIN,ms2); break;
    case 1: WRITE( Y_MS2_PIN,ms2); break;
    case 2: WRITE( Z_MS2_PIN,ms2); break;
    case 3: WRITE(E0_MS2_PIN,ms2); break;
    #if defined(E1_MS2_PIN) && E1_MS2_PIN > -1
    case 4: WRITE(E1_MS2_PIN,ms2); break;
    #endif
  }
}

void microstep_mode(uint8_t driver, uint8_t stepping_mode)
{
  switch(stepping_mode)
  {
    case 1: microstep_ms(driver,MICROSTEP1); break;
    case 2: microstep_ms(driver,MICROSTEP2); break;
    case 4: microstep_ms(driver,MICROSTEP4); break;
    case 8: microstep_ms(driver,MICROSTEP8); break;
    case 16: microstep_ms(driver,MICROSTEP16); break;
  }
}

void microstep_readings()
{
      SERIAL_PROTOCOLLNPGM("MS1,MS2 Pins");
      SERIAL_PROTOCOLPGM("X: ");
      SERIAL_PROTOCOL(   READ(X_MS1_PIN));
      SERIAL_PROTOCOLLN( READ(X_MS2_PIN));
      SERIAL_PROTOCOLPGM("Y: ");
      SERIAL_PROTOCOL(   READ(Y_MS1_PIN));
      SERIAL_PROTOCOLLN( READ(Y_MS2_PIN));
      SERIAL_PROTOCOLPGM("Z: ");
      SERIAL_PROTOCOL(   READ(Z_MS1_PIN));
      SERIAL_PROTOCOLLN( READ(Z_MS2_PIN));
      SERIAL_PROTOCOLPGM("E0: ");
      SERIAL_PROTOCOL(   READ(E0_MS1_PIN));
      SERIAL_PROTOCOLLN( READ(E0_MS2_PIN));
      #if defined(E1_MS1_PIN) && E1_MS1_PIN > -1
      SERIAL_PROTOCOLPGM("E1: ");
      SERIAL_PROTOCOL(   READ(E1_MS1_PIN));
      SERIAL_PROTOCOLLN( READ(E1_MS2_PIN));
      #endif
}
#endif //!TMC2130
