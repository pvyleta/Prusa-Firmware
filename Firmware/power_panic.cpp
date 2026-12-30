#include "Configuration.h"
#include "config.h"

#ifdef UVLO_SUPPORT
#include <avr/wdt.h>
#include <Arduino.h> // For HIGH and LOW macros
#include "backlight.h"
#include "cardreader.h"
#include "cmdqueue.h"
#include "eeprom.h"
#include "fastio.h"
#include "language.h"
#include "lcd.h"
#include "mesh_bed_leveling.h"
#include "mesh_bed_calibration.h"
#include "messages.h"
#include "planner.h"
#include "power_panic.h"
#include "stepper.h"
#include "system_timer.h"
#include "tmc2130.h"
#include "temperature.h"
#include "ultralcd.h"
#ifdef FAST_POWER_PANIC
#ifndef XFLASH
#error "FAST_POWER_PANIC needs a printer with external flash"
#endif
#include <util/crc16.h>
#include <util/delay.h>
#include "fancheck.h"
#include "xflash.h"
#include "xflash_layout.h"
#endif //FAST_POWER_PANIC

static const char MSG_INT4[] PROGMEM = "INT4";

static bool recover_machine_state_after_power_panic();
static void restore_print_from_eeprom(bool mbl_was_active);

#ifdef FAST_POWER_PANIC
// The processor may live only some 20 ms after the warning, and the EEPROM takes 3.4 ms a byte (issue 266). So the
// handler first switches everything off that draws power, then programs the state of the print into an erased sector of
// the external flash (two pages, 0.4 to 2.4 ms each by the datasheets), and lifts the nozzle with what power is left.
// uvlo_load_record() copies the record to the usual EEPROM places at the next start: the recovery reads it there.
//
// The sector, all bytes FFh until written:
//   0    pp_header_t, the values of pp_fields[] in their order, CRC16
//   512  TEST_LOG builds: byte n is cleared n ms after the panic, for how long the save took and the power lasted
//   768  byte n is cleared when the Z lift is nearer to its (n+1)th electrical period than to the nth. A motor that
//        loses power there settles on that period, so the height is known wherever the power ends.
#define PP_ALIVE 512
#define PP_LIFT  768
#define PP_END   1024
#define PP_MAGIC 0x5050
#define PP_VERSION 1 // with every change of pp_header_t or pp_fields[]

struct pp_header_t {
    uint16_t magic;
    uint8_t version;
    uint8_t state;    // EEPROM_UVLO after the restart
    float z_period;   // mm per electrical period of Z
};

struct pp_field_t {
    const void *ram;
    uint16_t eeprom;
    uint8_t size;
};

static const pp_field_t pp_fields[] PROGMEM = {
    // Z where the motor settles without power. Alone in the record of uvlo_tiny().
    { &current_position[Z_AXIS], EEPROM_UVLO_TINY_CURRENT_POSITION_Z, 4 },
    { &saved_pos[Z_AXIS], EEPROM_UVLO_CURRENT_POSITION_Z, 4 },
    { &saved_pos[E_AXIS], EEPROM_UVLO_CURRENT_POSITION_E, 4 },
    { &saved_pos[X_AXIS], EEPROM_UVLO_CURRENT_POSITION, 8 },
    { &saved_extruder_relative_mode, EEPROM_UVLO_E_ABS, 1 }, // inverted by uvlo_()
    { &saved_sdpos, EEPROM_FILE_POSITION, 4 },
    { mbl.z_values, EEPROM_UVLO_MESH_BED_LEVELING_FULL, sizeof(mbl.z_values) },
    { &saved_feedrate2, EEPROM_UVLO_FEEDRATE, 2 },
    { &feedmultiply, EEPROM_UVLO_FEEDMULTIPLY, 2 },
    { &saved_extruder_temperature, EEPROM_UVLO_TARGET_HOTEND, 2 },
    { &saved_bed_temperature, EEPROM_UVLO_TARGET_BED, 1 },
    { &saved_fan_speed, EEPROM_UVLO_FAN_SPEED, 1 },
    { &extruder_multiplier[0], EEPROM_EXTRUDER_MULTIPLIER_0, 4 },
    { &extrudemultiply, EEPROM_EXTRUDEMULTIPLY, 2 },
    { &cs.acceleration, EEPROM_UVLO_ACCELL, 4 },
    { &cs.retract_acceleration, EEPROM_UVLO_RETRACT_ACCELL, 4 },
    { &cs.travel_acceleration, EEPROM_UVLO_TRAVEL_ACCELL, 4 },
    { saved_start_position, EEPROM_UVLO_SAVED_START_POSITION, sizeof(saved_start_position) },
    { &saved_segment_idx, EEPROM_UVLO_SAVED_SEGMENT_IDX, 2 },
    { &saved_printing_type, EEPROM_UVLO_PRINT_TYPE, 1 },
#ifdef LIN_ADVANCE
    { &extruder_advance_K, EEPROM_UVLO_LA_K, 4 },
#endif
#ifdef PREVENT_DANGEROUS_EXTRUDE
    { &extrude_min_temp, EEPROM_UVLO_EXTRUDE_MINTEMP, 2 },
#endif
    { cs.max_acceleration_mm_per_s2_normal, EEPROM_UVLO_ACCELL_MM_S2_NORMAL, 16 },
    { cs.max_acceleration_mm_per_s2_silent, EEPROM_UVLO_ACCELL_MM_S2_SILENT, 16 },
    { cs.max_feedrate_normal, EEPROM_UVLO_MAX_FEEDRATE_NORMAL, 16 },
    { cs.max_feedrate_silent, EEPROM_UVLO_MAX_FEEDRATE_SILENT, 16 },
    { &cs.minimumfeedrate, EEPROM_UVLO_MIN_FEEDRATE, 4 },
    { &cs.mintravelfeedrate, EEPROM_UVLO_MIN_TRAVEL_FEEDRATE, 4 },
    { &cs.min_segment_time_us, EEPROM_UVLO_MIN_SEGMENT_TIME_US, 4 },
    { cs.max_jerk, EEPROM_UVLO_MAX_JERK, 16 },
    { &did_pause_print, EEPROM_UVLO_Z_LIFTED, 1 },
};
#define PP_NUM_FIELDS (sizeof(pp_fields) / sizeof(pp_fields[0]))

// The sector is erased and answers; if not, the state goes to the EEPROM as it did before
static bool pp_flash_ready;

static uint8_t pp_num_fields(uint8_t state) {
    return (state == PowerPanic::PENDING_RECOVERY) ? PP_NUM_FIELDS : 1;
}

static void pp_read(uint16_t offset, void *data, uint8_t size) {
    xflash_rd_data(PP_RECORD_OFFSET + offset, (uint8_t*)data, size);
}

// Lowest (first) or highest cleared byte of a page, counted from 1; 0 if there is none
static uint8_t pp_find_mark(uint16_t page, bool first) {
    uint8_t found = 0;
    for (uint8_t i = 0; i < 255; ++i) {
        uint8_t b;
        pp_read(page + i, &b, 1);
        if (!b) {
            found = i + 1;
            if (first) break;
        }
    }
    return found;
}

static bool pp_sector_erased() {
    for (uint16_t i = 0; i < PP_END; ++i) {
        uint8_t b;
        pp_read(i, &b, 1);
        if (b != 0xFF) return false;
    }
    return true;
}

// Clears one byte of the sector
static void pp_mark(uint16_t offset) {
    xflash_program_begin(PP_RECORD_OFFSET + offset);
    xflash_program_byte(0);
    xflash_program_end();
}

static void pp_count_failure() {
    eeprom_increment_byte((uint8_t*)EEPROM_POWER_COUNT);
    eeprom_increment_word((uint16_t*)EEPROM_POWER_COUNT_TOT);
}

void uvlo_load_record() {
    XFLASH_SPI_ENTER();
    xflash_wait_busy();
    pp_flash_ready = pp_sector_erased();
    if (pp_flash_ready) return;

    pp_header_t h;
    pp_read(0, &h, sizeof(h));
    if (h.magic == PP_MAGIC && h.version == PP_VERSION
        && (h.state == PowerPanic::PENDING_RECOVERY || h.state == PowerPanic::PENDING_RECOVERY_RETRY))
    {
        const uint8_t fields = pp_num_fields(h.state);
        uint16_t size = sizeof(h);
        for (uint8_t i = 0; i < fields; ++i) size += pgm_read_byte(&pp_fields[i].size);
        uint16_t crc = 0xFFFF;
        // over the stored CRC too: the result is 0 if the record is complete
        for (uint16_t i = 0; i < size + 2; ++i) {
            uint8_t b;
            pp_read(i, &b, 1);
            crc = _crc_ccitt_update(crc, b);
        }
        if (!crc) {
            // A power failure in here does no harm: the record stays valid until the sector is erased below
            uint16_t offset = sizeof(h);
            for (uint8_t i = 0; i < fields; ++i) {
                uint8_t *dst = (uint8_t*)pgm_read_word(&pp_fields[i].eeprom);
                for (uint8_t n = pgm_read_byte(&pp_fields[i].size); n; --n) {
                    uint8_t b;
                    pp_read(offset++, &b, 1);
                    // Z follows below, with the lift
                    if (i) eeprom_update_byte_notify(dst, b);
                    ++dst;
                }
            }
            float z;
            pp_read(sizeof(h), &z, sizeof(z));
            const uint8_t lift = pp_find_mark(PP_LIFT, false);
            eeprom_update_float_notify((float*)EEPROM_UVLO_TINY_CURRENT_POSITION_Z, z + lift * h.z_period);
            eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO, h.state);
            pp_count_failure();
#ifdef TEST_LOG
            printf_P(PSTR("UVLO record: saved %u ms, power %u ms, lift %u\n"),
                pp_find_mark(PP_ALIVE, true), pp_find_mark(PP_ALIVE, false), lift);
#endif //TEST_LOG
            // The record is used up, also if the erase below fails: it must never overwrite a later state
            pp_mark(offsetof(pp_header_t, state));
            xflash_wait_busy();
        }
    }
    xflash_enable_wr();
    xflash_sector_erase(PP_RECORD_OFFSET);
    xflash_wait_busy();
    pp_flash_ready = pp_sector_erased();
}

// Everything that draws power, except Z: it lifts the nozzle later. Interrupts are off.
static void pp_cut_power() {
    WRITE(HEATER_0_PIN, LOW);
    // the bed's PWM would finish its period first (heatbed_pwm.cpp). It stays off until the restart
    TIMSK0 &= ~_BV(TOIE0);
    TCCR0A &= ~(_BV(COM0B1) | _BV(COM0B0));
    WRITE(HEATER_BED_PIN, LOW);
    disable_x();
    disable_y();
    disable_e0();
    fanSpeedSoftPwm = 0;
    WRITE(FAN_PIN, LOW);
    setExtruderAutoFanState(2); // off
    WRITE(BEEPER, LOW);
#ifdef LCD_BL_PIN
    backlightMode = BACKLIGHT_MODE_DIM;
    backlightLevel_LOW = 0;
    backlight_update();
#endif //LCD_BL_PIN

    // The panic may have come in the middle of a transfer to any of the chips on the SPI bus: release it
    _delay_us(5); // the byte in transfer
    WRITE(SDSS, HIGH);
    WRITE(XFLASH_PIN_CS, HIGH);
    WRITE(X_TMC2130_CS, HIGH);
    WRITE(Y_TMC2130_CS, HIGH);
    WRITE(Z_TMC2130_CS, HIGH);
    WRITE(E0_TMC2130_CS, HIGH);
    (void)SPSR; (void)SPDR; // clears a SPIF left behind
}

static uint16_t pp_offset; // of the next byte of the record
static uint16_t pp_crc;

// Adds to the record, going on in the next page where one is full. The checksum is worked out during the transfer:
// 4 us a byte instead of 12 us with xflash_program_byte() and the checksum after it.
static void pp_put(const void *data, uint8_t size) {
    const uint8_t *src = (const uint8_t*)data;
    uint16_t crc = pp_crc;
    do {
        if (!(uint8_t)pp_offset) {
            if (pp_offset) xflash_program_end();
            xflash_program_begin(PP_RECORD_OFFSET + pp_offset);
        }
        ++pp_offset;
        const uint8_t b = *src++; // NOSONAR: false positive, the analyzer cannot follow a struct read as bytes
        SPDR = b;
        crc = _crc_ccitt_update(crc, b);
        while (!(SPSR & _BV(SPIF)));
        (void)SPDR;
    } while (--size);
    pp_crc = crc;
}

#ifdef TEST_LOG
static uint32_t pp_start;     // time of the panic
#endif //TEST_LOG
static long pp_z_next;        // Z in steps where the motor comes nearer to the next electrical period
static uint8_t pp_z_periods;  // passed so far

// Notes how far Z is, and in TEST_LOG builds that the processor is still alive
static void pp_note() {
    if (!pp_flash_ready) return;
#ifdef TEST_LOG
    static uint8_t last = 0xFF;
    const uint32_t t = _millis() - pp_start;
    if (t < 255 && (uint8_t)t != last) {
        last = t;
        pp_mark(PP_ALIVE + last);
    }
#endif //TEST_LOG
    if (st_get_position(Z_AXIS) >= pp_z_next) {
        pp_mark(PP_LIFT + pp_z_periods++);
        pp_z_next += 4 * tmc2130_get_res(Z_AXIS);
    }
}

static void pp_finish_moves() {
    while (blocks_queued()
#ifdef FTS_STEPPER
           || st_fts_busy()
#endif
           ) pp_note();
    pp_note();
}

// Saves the state, then lifts Z by `shift` past the next full electrical period of its motor (not at all if shift is 0)
// and switches Z off. Without a usable flash sector the lift comes first. The steppers are stopped, the planner is empty.
static void pp_save_and_lift(uint8_t state, float shift) {
    // Clean the input command queue, inhibit serial processing using saved_printing
    cmdqueue_reset();
    card.sdprinting = false;
    saved_printing = true;
    planner_aborted = false;
    sei();

    // Without power the Z motor settles on the nearest electrical period (MSCNT 0)
    const uint16_t res = tmc2130_get_res(Z_AXIS); // steps per full step; a period is 4 full steps
    const uint16_t in_period = tmc2130_rd_MSCNT(Z_AXIS) / (256 / res); // steps
    const uint16_t period = 4 * res;
    const bool up = in_period >= period / 2;
    const float z = current_position[Z_AXIS];
    current_position[Z_AXIS] = z + (int16_t)((up ? period : 0) - in_period) / cs.axis_steps_per_mm[Z_AXIS];
    pp_z_next = st_get_position(Z_AXIS) + (up ? period : 0) + period / 2 - in_period;

    const uint8_t fields = pp_num_fields(state);
    if (pp_flash_ready) {
        XFLASH_SPI_ENTER();
        const pp_header_t h = { PP_MAGIC, PP_VERSION, state, period / cs.axis_steps_per_mm[Z_AXIS] };
        pp_crc = 0xFFFF;
        pp_put(&h, sizeof(h));
        for (uint8_t i = 0; i < fields; ++i)
            pp_put((const void*)pgm_read_word(&pp_fields[i].ram), pgm_read_byte(&pp_fields[i].size));
        const uint16_t crc = pp_crc;
        pp_put(&crc, sizeof(crc));
        xflash_program_end();
        xflash_wait_busy();
        pp_note();
    }

    current_position[Z_AXIS] = z;
    if (shift) {
        current_position[Z_AXIS] += (period - in_period) / cs.axis_steps_per_mm[Z_AXIS] + shift;
        plan_buffer_line_curposXYZE(homing_feedrate[Z_AXIS]/60);
        pp_finish_moves();
    }
    if (!pp_flash_ready) {
        // About 1 s, so after the lift as in stock: the nozzle is off the print even if the power ends in here
        for (uint8_t i = 0; i < fields; ++i)
            eeprom_update_block_notify((const void*)pgm_read_word(&pp_fields[i].ram),
                (void*)pgm_read_word(&pp_fields[i].eeprom), pgm_read_byte(&pp_fields[i].size));
        eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO, state);
        pp_count_failure();
    }
}

// Is the nozzle still at the height of the print?
static bool pp_nozzle_down() {
    const float x = eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION + 0));
    const float y = eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION + 4));
    // current_position is the physical Z, and the mesh is the one of the print (zeros if it had none)
    return current_position[Z_AXIS] - eeprom_read_float((float*)EEPROM_UVLO_CURRENT_POSITION_Z) - mbl.get_z(x, y) < 0.4f;
}
#endif //FAST_POWER_PANIC


static void uvlo_drain_reset() {
    // burn all that residual power
    wdt_enable(WDTO_1S);
    WRITE(BEEPER,HIGH);
    lcd_clear();
    lcd_puts_at_P(0, 1, MSG_POWERPANIC_DETECTED);
    while(1);
}


#ifdef FAST_POWER_PANIC
// Neither handler returns to what it interrupted, so both start on an empty stack: INT4_vect drops what the main
// loop and the interrupts it came in had on theirs. The handler needs about 0.3 KB itself and 0.25 KB for the
// interrupts of its moves, and the main loop can be 0.5 KB deep in a print (0.6 KB in a home that tunes) of the
// 1.2 KB there are. Not inlined: a frame made before the stack is emptied would lie where the new stack grows.
#define PP_HANDLER __attribute__((noinline))
#define PP_EMPTY_STACK() (SP = RAMEND)
#else
#define PP_HANDLER
#define PP_EMPTY_STACK() do {} while (0)
#endif //FAST_POWER_PANIC

PP_HANDLER void uvlo_() {
#if defined(FAST_POWER_PANIC) && defined(TEST_LOG)
    const uint16_t stack_used = RAMEND - SP; // the return address and the registers this function keeps
#endif
    unsigned long time_start = _millis();

    // True if a print is already saved to RAM
    const bool print_saved_in_ram = saved_printing && (saved_printing_type != PowerPanic::PRINT_TYPE_NONE);
    const bool pos_invalid = mesh_bed_leveling_flag || homing_flag;

    // Conserve as much power as soon as possible
#ifdef FAST_POWER_PANIC
    pp_cut_power();
#ifdef TEST_LOG
    pp_start = time_start;
#endif //TEST_LOG
#else
    // Turn off the LCD backlight
#ifdef LCD_BL_PIN
    backlightMode = BACKLIGHT_MODE_DIM;
    backlightLevel_LOW = 0;
    backlight_update();
#endif //LCD_BL_PIN

    // Disable X and Y motors to conserve power
    disable_x();
    disable_y();
#endif //FAST_POWER_PANIC

    // Minimise Z and E motor currents (Hold and Run)
#ifdef TMC2130
    currents[Z_AXIS].setiHold(20);
    currents[Z_AXIS].setiRun(20);
    tmc2130_setup_chopper(Z_AXIS, tmc2130_mres[Z_AXIS]);
    currents[E_AXIS].setiHold(20);
    currents[E_AXIS].setiRun(20);
    tmc2130_setup_chopper(E_AXIS, tmc2130_mres[E_AXIS]);
#endif //TMC2130

    if (!print_saved_in_ram && !isPartialBackupAvailable)
    {
        saved_bed_temperature = target_temperature_bed;
        saved_extruder_temperature = target_temperature[active_extruder];
        saved_extruder_relative_mode = axis_relative_modes & E_AXIS_MASK;
        saved_fan_speed = fanSpeed;
    }

    // Stop all heaters before continuing
    disable_heater();

    // Fetch data not included in a partial back-up
    if (!print_saved_in_ram) {
        // Calculate the file position, from which to resume this print.
        save_print_file_state();

        // save the global state at planning time
        save_planner_global_state();
    }

    // From this point on and up to the print recovery, Z should not move during X/Y travels and
    // should be controlled precisely. Reset the MBL status before planner_abort_hard in order to
    // get the physical Z for further manipulation.
    bool mbl_was_active = mbl.active;
    mbl.active = false;

    // After this call, the planner queue is emptied and the current_position is set to a current logical coordinate.
    // The logical coordinate will likely differ from the machine coordinate if the skew calibration and mesh bed leveling
    // are in action.
    planner_abort_hard();
#ifdef FTS_STEPPER
    // INT4 may have come in while the time-sliced producer was running (it runs with interrupts
    // on). That producer never resumes, and its busy flag would keep every later tick from
    // moving the retract, the Z lift and the X park below.
    st_fts_after_isr_abort();
#endif

    // When there is no position already saved, then we must grab whatever the current position is.
    // This is most likely a position where the printer is in the middle of a G-code move
    if (!print_saved_in_ram && !isPartialBackupAvailable)
    {
        memcpy(saved_pos, current_position, sizeof(saved_pos));
        if (pos_invalid) saved_pos[X_AXIS] = X_COORD_INVALID;
    }

    // Store the print logical Z position, which we need to recover (a slight error here would be
    // recovered on the next Gcode instruction, while a physical location error would not)
    float logical_z = saved_pos[Z_AXIS];
    if(mbl_was_active) {
        // Mesh bed leveling was being actively applied to the Z-position. Revert the
        // mesh bed leveling offset value.
        logical_z -= mbl.get_z(saved_pos[X_AXIS], saved_pos[Y_AXIS]);
    }
#ifdef FAST_POWER_PANIC
    // The handler never returns: the variables are made what the recovery reads
    saved_pos[Z_AXIS] = logical_z;
    saved_extruder_relative_mode = !saved_extruder_relative_mode;
    if (!mbl_was_active) memset(mbl.z_values, 0, sizeof(mbl.z_values));
    pp_save_and_lift(PowerPanic::PENDING_RECOVERY, UVLO_Z_AXIS_SHIFT);

    // Retract
    current_position[E_AXIS] -= default_retraction;
    plan_buffer_line_curposXYZE(95);
    pp_finish_moves();
    disable_e0();
    poweroff_z();
#else
    eeprom_update_float_notify((float*)EEPROM_UVLO_CURRENT_POSITION_Z, logical_z);

    // Store the print E position before we lose track
    eeprom_update_float_notify((float*)(EEPROM_UVLO_CURRENT_POSITION_E), saved_pos[E_AXIS]);
    eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_E_ABS, !saved_extruder_relative_mode);

    // Clean the input command queue, inhibit serial processing using saved_printing
    cmdqueue_reset();
    card.sdprinting = false;
    saved_printing = true;

    // Enable stepper driver interrupt to move Z axis. This should be fine as the planner and
    // command queues are empty, SD card printing is disabled, usb is inhibited.
    planner_aborted = false;
    sei();

    // Retract
    current_position[E_AXIS] -= default_retraction;
    plan_buffer_line_curposXYZE(95);
    st_synchronize();
    disable_e0();

    // Read out the current Z motor microstep counter to move the axis up towards
    // a full step before powering off. NOTE: we need to ensure to schedule more
    // than "dropsegments" steps in order to move (this is always the case here
    // due to UVLO_Z_AXIS_SHIFT being used)
    uint16_t z_res = tmc2130_get_res(Z_AXIS);
    uint16_t z_microsteps = tmc2130_rd_MSCNT(Z_AXIS);
    current_position[Z_AXIS] += float(1024 - z_microsteps)
                                / (z_res * cs.axis_steps_per_mm[Z_AXIS])
                                + UVLO_Z_AXIS_SHIFT;
    plan_buffer_line_curposXYZE(homing_feedrate[Z_AXIS]/60);
    st_synchronize();
    poweroff_z();

    // Write the file position.
    eeprom_update_dword_notify((uint32_t*)(EEPROM_FILE_POSITION), saved_sdpos);

    // Store the mesh bed leveling offsets. This is 2*7*7=98 bytes, which takes 98*3.4us=333us in worst case.
    for (uint8_t mesh_point = 0; mesh_point < MESH_NUM_X_POINTS * MESH_NUM_Y_POINTS; ++ mesh_point)
    {
        uint8_t ix = mesh_point % MESH_NUM_X_POINTS; // from 0 to MESH_NUM_X_POINTS - 1
        uint8_t iy = mesh_point / MESH_NUM_X_POINTS;
        // Scale the z value to 1u resolution.
        int16_t v = mbl_was_active ? mbl.z_values[iy][ix] : 0;
        eeprom_update_word_notify((uint16_t*)(EEPROM_UVLO_MESH_BED_LEVELING_FULL +2*mesh_point), *reinterpret_cast<uint16_t*>(&v));
    }

    // Write the _final_ Z position
    eeprom_update_float_notify((float*)EEPROM_UVLO_TINY_CURRENT_POSITION_Z, current_position[Z_AXIS]);

    // Store the current position.
    eeprom_update_float_notify((float*)(EEPROM_UVLO_CURRENT_POSITION + 0), saved_pos[X_AXIS]);
    eeprom_update_float_notify((float*)(EEPROM_UVLO_CURRENT_POSITION + 4), saved_pos[Y_AXIS]);

    // Store the current feed rate, temperatures, fan speed and extruder multipliers (flow rates)
    eeprom_update_word_notify((uint16_t*)EEPROM_UVLO_FEEDRATE, saved_feedrate2);
    eeprom_update_word_notify((uint16_t*)EEPROM_UVLO_FEEDMULTIPLY, feedmultiply);
    eeprom_update_word_notify((uint16_t*)EEPROM_UVLO_TARGET_HOTEND, saved_extruder_temperature);
    eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_TARGET_BED, saved_bed_temperature);
    eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_FAN_SPEED, saved_fan_speed);
    eeprom_update_float_notify((float*)(EEPROM_EXTRUDER_MULTIPLIER_0), extruder_multiplier[0]);
    eeprom_update_word_notify((uint16_t*)(EEPROM_EXTRUDEMULTIPLY), (uint16_t)extrudemultiply);

    eeprom_update_float_notify((float*)(EEPROM_UVLO_ACCELL), cs.acceleration);
    eeprom_update_float_notify((float*)(EEPROM_UVLO_RETRACT_ACCELL), cs.retract_acceleration);
    eeprom_update_float_notify((float*)(EEPROM_UVLO_TRAVEL_ACCELL), cs.travel_acceleration);

    // Store the saved target
    eeprom_update_block_notify(saved_start_position, (float *)EEPROM_UVLO_SAVED_START_POSITION, sizeof(saved_start_position));

    eeprom_update_word_notify((uint16_t*)EEPROM_UVLO_SAVED_SEGMENT_IDX, saved_segment_idx);
    eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_PRINT_TYPE, saved_printing_type);

#ifdef LIN_ADVANCE
    eeprom_update_float_notify((float*)(EEPROM_UVLO_LA_K), extruder_advance_K);
#endif

#ifdef PREVENT_DANGEROUS_EXTRUDE
    eeprom_update_word_notify((uint16_t*)EEPROM_UVLO_EXTRUDE_MINTEMP, extrude_min_temp);
#endif //PREVENT_DANGEROUS_EXTRUDE
    eeprom_update_block_notify(cs.max_acceleration_mm_per_s2_normal, (uint32_t *)EEPROM_UVLO_ACCELL_MM_S2_NORMAL, sizeof(cs.max_acceleration_mm_per_s2_normal));
    eeprom_update_block_notify(cs.max_acceleration_mm_per_s2_silent, (uint32_t *)EEPROM_UVLO_ACCELL_MM_S2_SILENT, sizeof(cs.max_acceleration_mm_per_s2_silent));
    eeprom_update_block_notify(cs.max_feedrate_normal, (float *)EEPROM_UVLO_MAX_FEEDRATE_NORMAL, sizeof(cs.max_feedrate_normal));
    eeprom_update_block_notify(cs.max_feedrate_silent, (float *)EEPROM_UVLO_MAX_FEEDRATE_SILENT, sizeof(cs.max_feedrate_silent));
    eeprom_update_float_notify((float *)(EEPROM_UVLO_MIN_FEEDRATE), cs.minimumfeedrate);
    eeprom_update_float_notify((float *)(EEPROM_UVLO_MIN_TRAVEL_FEEDRATE), cs.mintravelfeedrate);
    eeprom_update_dword_notify((uint32_t *)(EEPROM_UVLO_MIN_SEGMENT_TIME_US), cs.min_segment_time_us);
    eeprom_update_block_notify(cs.max_jerk, (float *)EEPROM_UVLO_MAX_JERK, sizeof(cs.max_jerk));
    // Finally store the "power outage" flag.
    if (did_pause_print) {
        eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_Z_LIFTED, 1);
    }

    eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO, PowerPanic::PENDING_RECOVERY);

    // Increment power failure counter
    eeprom_increment_byte((uint8_t*)EEPROM_POWER_COUNT);
    eeprom_increment_word((uint16_t*)EEPROM_POWER_COUNT_TOT);
#endif //FAST_POWER_PANIC

    printf_P(_N("UVLO - end %d\n"), _millis() - time_start);
#if defined(FAST_POWER_PANIC) && defined(TEST_LOG)
    printf_P(PSTR("UVLO stack %u\n"), stack_used);
#endif
    WRITE(BEEPER,HIGH);

    // All is set: with all the juice left, try to move extruder away to detach the nozzle completely from the print
    poweron_z();
    current_position[X_AXIS] = (current_position[X_AXIS] < 0.5f * (X_MIN_POS + X_MAX_POS)) ? X_MIN_POS : X_MAX_POS;
    plan_buffer_line_curposXYZE(500);
#ifdef FAST_POWER_PANIC
    pp_finish_moves();
    wdt_enable(WDTO_1S);
    while(1) pp_note();
#else
    st_synchronize();

    wdt_enable(WDTO_1S);
    while(1);
#endif //FAST_POWER_PANIC
}


PP_HANDLER static void uvlo_tiny() {
    unsigned long time_start = _millis();

    // Conserve power as soon as possible.
#ifdef FAST_POWER_PANIC
    pp_cut_power();
#ifdef TEST_LOG
    pp_start = time_start;
#endif //TEST_LOG
#else
    disable_x();
    disable_y();
    disable_e0();
#endif //FAST_POWER_PANIC

#ifdef TMC2130
    currents[Z_AXIS].setiHold(20);
    currents[Z_AXIS].setiRun(20);
    tmc2130_setup_chopper(Z_AXIS, tmc2130_mres[Z_AXIS]);
#endif //TMC2130

    // Stop all heaters
    disable_heater();

    // When power is interrupted on the _first_ recovery an attempt can be made to raise the
    // extruder, causing the Z position to change. Similarly, when recovering, the Z position is
    // lowered. In such cases we cannot just save Z, we need to re-align the steppers to a fullstep.
    // Disable MBL (if not already) to work with physical coordinates.
    mbl.active = false;
    planner_abort_hard();
#ifdef FTS_STEPPER
    // INT4 may have come in while the time-sliced producer was running (it runs with interrupts
    // on). That producer never resumes, and its busy flag would keep every later tick from
    // moving the retract, the Z lift and the X park below.
    st_fts_after_isr_abort();
#endif

#ifdef FAST_POWER_PANIC
    // Lift only if Z has moved since the last failure (small roundoffs are ignored)
    const bool moved = fabs(current_position[Z_AXIS] - eeprom_read_float((float*)(EEPROM_UVLO_TINY_CURRENT_POSITION_Z))) >= 1.f/cs.axis_steps_per_mm[Z_AXIS];
    pp_save_and_lift(PowerPanic::PENDING_RECOVERY_RETRY, moved ? UVLO_TINY_Z_AXIS_SHIFT : 0);
    poweroff_z();
#else
    // Allow for small roundoffs to be ignored
    if(fabs(current_position[Z_AXIS] - eeprom_read_float((float*)(EEPROM_UVLO_TINY_CURRENT_POSITION_Z))) >= 1.f/cs.axis_steps_per_mm[Z_AXIS])
    {
        // Clean the input command queue, inhibit serial processing using saved_printing
        cmdqueue_reset();
        card.sdprinting = false;
        saved_printing = true;

        // Enable stepper driver interrupt to move Z axis. This should be fine as the planner and
        // command queues are empty, SD card printing is disabled, usb is inhibited.
        planner_aborted = false;
        sei();

        // The axis was moved: adjust Z as done on a regular UVLO.
        uint16_t z_res = tmc2130_get_res(Z_AXIS);
        uint16_t z_microsteps = tmc2130_rd_MSCNT(Z_AXIS);
        current_position[Z_AXIS] += float(1024 - z_microsteps)
                                    / (z_res * cs.axis_steps_per_mm[Z_AXIS])
                                    + UVLO_TINY_Z_AXIS_SHIFT;
        plan_buffer_line_curposXYZE(homing_feedrate[Z_AXIS]/60);
        st_synchronize();
        poweroff_z();

        // Update Z position
        eeprom_update_float_notify((float*)(EEPROM_UVLO_TINY_CURRENT_POSITION_Z), current_position[Z_AXIS]);
    }

    // Update the the "power outage" flag.
    eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO, PowerPanic::PENDING_RECOVERY_RETRY);

    // Increment power failure counter
    eeprom_increment_byte((uint8_t*)EEPROM_POWER_COUNT);
    eeprom_increment_word((uint16_t*)EEPROM_POWER_COUNT_TOT);
#endif //FAST_POWER_PANIC

    printf_P(_N("UVLO_TINY - end %d\n"), _millis() - time_start);
    uvlo_drain_reset();
}

void setup_uvlo_interrupt() {
    DDRE &= ~(1 << 4); //input pin
    PORTE &= ~(1 << 4); //no internal pull-up

    // sensing falling edge
    EICRB |= (1 << 0);
    EICRB &= ~(1 << 1);

    // enable INT4 interrupt
    EIMSK |= (1 << 4);

    // check if power was lost before we armed the interrupt
    if(!(PINE & (1 << 4)) && printer_recovering())
    {
        SERIAL_ECHOLNRPGM(MSG_INT4);
        uvlo_drain_reset();
    }
}

ISR(INT4_vect) {
    EIMSK &= ~(1 << 4); //disable INT4 interrupt to make sure that this code will be executed just once
#ifndef FAST_POWER_PANIC // half a millisecond; the handler ends with a message of its own
    SERIAL_ECHOLNRPGM(MSG_INT4);
#endif
    if (eeprom_read_byte((uint8_t*)EEPROM_UVLO) == PowerPanic::NO_PENDING_RECOVERY)
    {
        if(printer_active()) {
            PP_EMPTY_STACK();
            uvlo_();
        }
    } else {
        // There is already a pending recovery waiting. Power outage in this scenario
        // arrives before we can fully recover the print. In that case call a 'tiny'
        // version of uvlo_() which doesn't overwrite the print state already waiting in EEPROM
        PP_EMPTY_STACK();
        uvlo_tiny();
    }
}

void recover_print(uint8_t automatic) {
    lcd_setstatuspgm(_T(MSG_RECOVERING_PRINT));

    // Recover position, temperatures and extrude_multipliers
    bool mbl_was_active = recover_machine_state_after_power_panic();

#ifdef FAST_POWER_PANIC
    // True if the last power failure came before the nozzle got clear of the print. The nozzle may have frozen to it:
    // heat before lifting, or the lift pulls the print off the bed. Also if an earlier recovery ended before its lift.
    const bool nozzle_down = pp_nozzle_down();
    if (nozzle_down) eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_Z_LIFTED, 0);
#endif //FAST_POWER_PANIC

    // Undo PP Z Lift by setting current Z pos to + Z_PAUSE_LIFT
    // With first PP or Pause + PP the Z has been already lift.
    // After a reboot the printer doesn't know the Z height and we have to set its previous value
    if(eeprom_read_byte((uint8_t*)EEPROM_UVLO_Z_LIFTED) == 1 ) {
        current_position[Z_AXIS] += Z_PAUSE_LIFT;
    }

    // Lift the print head ONCE plus Z_PAUSE_LIFT first to avoid collisions with oozed material with the print,
    if(eeprom_read_byte((uint8_t*)EEPROM_UVLO_Z_LIFTED) == 0) {
#ifdef FAST_POWER_PANIC
        if (nozzle_down) enquecommandf_P(PSTR("M109 S%d"), target_temperature[active_extruder]);
#endif //FAST_POWER_PANIC
        enquecommandf_P(PSTR("G1 Z%.3f F800"), current_position[Z_AXIS] + Z_PAUSE_LIFT);
        eeprom_update_byte_notify((uint8_t*)EEPROM_UVLO_Z_LIFTED, 1);
    }

    // Home X and Y axes. Homing just X and Y shall not touch the babystep and the world2machine
    // transformation status. G28 will not touch Z when MBL is off.
    enquecommand_P(PSTR("G28 X Y"));
    // Set the target bed and nozzle temperatures and wait.
    enquecommandf_P(PSTR("M104 S%d"), target_temperature[active_extruder]);
    enquecommandf_P(PSTR("M140 S%d"), target_temperature_bed);
    //No need to wait for hotend heatup while host printing, as print will pause and wait for host.
    if (eeprom_read_byte((uint8_t*)EEPROM_UVLO_PRINT_TYPE) == PowerPanic::PRINT_TYPE_SD) {
        enquecommandf_P(PSTR("M109 S%d"), target_temperature[active_extruder]);
    }
    enquecommand_P(MSG_M83); //E axis relative mode

    // If not automatically recoreverd (long power loss)
    if(automatic == 0){
        //Extrude some filament to stabilize the pressure
        enquecommand_P(PSTR("G1 E5 F120"));
        // Retract to be consistent with a short pause
        enquecommandf_P(G1_E_F2700, default_retraction);
    }

    puts_P(_N("Temperature Restored\n"));
    gcode_M114();

    // Restart the print.
    restore_print_from_eeprom(mbl_was_active);
    puts_P(_N("Done reading EEPROM\n"));
    gcode_M114();
}

bool recover_machine_state_after_power_panic() {
    // 1) Preset some dummy values for the XY axes
    current_position[X_AXIS] = 0;
    current_position[Y_AXIS] = 0;

    // 2) Restore the mesh bed leveling offsets, but not the MBL status.
    // This is 2*7*7=98 bytes, which takes 98*3.4us=333us in worst case.
    bool mbl_was_active = false;
    for (int8_t mesh_point = 0; mesh_point < MESH_NUM_X_POINTS * MESH_NUM_Y_POINTS; ++ mesh_point) {
        uint8_t ix = mesh_point % MESH_NUM_X_POINTS; // from 0 to MESH_NUM_X_POINTS - 1
        uint8_t iy = mesh_point / MESH_NUM_X_POINTS;
        // Scale the z value to 10u resolution.
        int16_t v;
        eeprom_read_block(&v, (void*)(EEPROM_UVLO_MESH_BED_LEVELING_FULL+2*mesh_point), 2);
        if (v != 0)
            mbl_was_active = true;
        mbl.z_values[iy][ix] = v;
    }

    // Recover the physical coordinate of the Z axis at the time of the power panic.
    // The current position after power panic is moved to the next closest 0th full step.
    current_position[Z_AXIS] = eeprom_read_float((float*)(EEPROM_UVLO_TINY_CURRENT_POSITION_Z));

    // Recover last E axis position
    current_position[E_AXIS] = eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION_E));

    // 3) Initialize the logical to physical coordinate system transformation.
    world2machine_initialize();

    // 4) Load the baby stepping value, which is expected to be active at the time of power panic.
    // The baby stepping value is used to reset the physical Z axis when rehoming the Z axis.
    babystep_load();

    // 5) Set the physical positions from the logical positions using the world2machine transformation
    // This is only done to inizialize Z/E axes with physical locations, since X/Y are unknown.
    clamp_to_software_endstops(current_position);
    set_destination_to_current();
    plan_set_position_curposXYZE();
    SERIAL_ECHOPGM("recover_machine_state_after_power_panic, initial ");
    print_world_coordinates();

    // 6) Power up the Z motors, mark their positions as known.
    axis_known_position[Z_AXIS] = true;
    enable_z();

    // 7) Recover the target temperatures.
    target_temperature[active_extruder] = eeprom_read_word((uint16_t*)EEPROM_UVLO_TARGET_HOTEND);
    target_temperature_bed = eeprom_read_byte((uint8_t*)EEPROM_UVLO_TARGET_BED);

    // 8) Recover extruder multipilers
    extruder_multiplier[0] = eeprom_read_float((float*)(EEPROM_EXTRUDER_MULTIPLIER_0));
    extrudemultiply = (int)eeprom_read_word((uint16_t*)(EEPROM_EXTRUDEMULTIPLY));

    // 9) Recover the saved target
    eeprom_read_block(saved_start_position, (float *)EEPROM_UVLO_SAVED_START_POSITION, sizeof(saved_start_position));

    saved_segment_idx = eeprom_read_word((uint16_t*)EEPROM_UVLO_SAVED_SEGMENT_IDX);

#ifdef LIN_ADVANCE
    extruder_advance_K = eeprom_read_float((float*)EEPROM_UVLO_LA_K);
#endif

#ifdef PREVENT_DANGEROUS_EXTRUDE
    extrude_min_temp = eeprom_read_word((uint16_t*)EEPROM_UVLO_EXTRUDE_MINTEMP);
#endif //PREVENT_DANGEROUS_EXTRUDE
    eeprom_read_block(cs.max_acceleration_mm_per_s2_normal, (uint32_t *)EEPROM_UVLO_ACCELL_MM_S2_NORMAL, sizeof(cs.max_acceleration_mm_per_s2_normal));
    eeprom_read_block(cs.max_acceleration_mm_per_s2_silent, (uint32_t *)EEPROM_UVLO_ACCELL_MM_S2_SILENT, sizeof(cs.max_acceleration_mm_per_s2_silent));
    eeprom_read_block(cs.max_feedrate_normal, (float *)EEPROM_UVLO_MAX_FEEDRATE_NORMAL, sizeof(cs.max_feedrate_normal));
    eeprom_read_block(cs.max_feedrate_silent, (float *)EEPROM_UVLO_MAX_FEEDRATE_SILENT, sizeof(cs.max_feedrate_silent));
    cs.minimumfeedrate = eeprom_read_float((float *)EEPROM_UVLO_MIN_FEEDRATE);
    cs.mintravelfeedrate = eeprom_read_float((float *)EEPROM_UVLO_MIN_TRAVEL_FEEDRATE);
    cs.min_segment_time_us = eeprom_read_dword((uint32_t *)EEPROM_UVLO_MIN_SEGMENT_TIME_US);
    eeprom_read_block(cs.max_jerk, (float *)EEPROM_UVLO_MAX_JERK, sizeof(cs.max_jerk));
     return mbl_was_active;
}

void restore_print_from_eeprom(bool mbl_was_active) {
    int feedrate_rec;
    int feedmultiply_rec;
    uint8_t fan_speed_rec;

    fan_speed_rec = eeprom_read_byte((uint8_t*)EEPROM_UVLO_FAN_SPEED);
    feedrate_rec = eeprom_read_word((uint16_t*)EEPROM_UVLO_FEEDRATE);
    feedmultiply_rec = eeprom_read_word((uint16_t*)EEPROM_UVLO_FEEDMULTIPLY);
    SERIAL_ECHOPGM("Feedrate:");
    MYSERIAL.print(feedrate_rec);
    SERIAL_ECHOPGM(", feedmultiply:");
    MYSERIAL.println(feedmultiply_rec);

    if (saved_printing_type == PowerPanic::PRINT_TYPE_SD)
    { // M23
        restore_file_from_sd();
    }

    // Move to the XY print position in logical coordinates, where the print has been killed, but
    // without shifting Z along the way. This requires performing the move without mbl.
    float pos_x = eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION + 0));
    float pos_y = eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION + 4));
    if (pos_x != X_COORD_INVALID) {
        enquecommandf_P(PSTR("G1 X%-.3f Y%-.3f F3000"), pos_x, pos_y);
    }

    // Enable MBL and switch to logical positioning
    if (mbl_was_active)
        enquecommand_P(PSTR("PRUSA MBL V1"));

    // Move the Z axis down to the print, in logical coordinates.
    enquecommandf_P(PSTR("G1 Z%-.3f"), eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION_Z)));

    // Restore acceleration settings
    float acceleration = eeprom_read_float((float*)(EEPROM_UVLO_ACCELL));
    float retract_acceleration = eeprom_read_float((float*)(EEPROM_UVLO_RETRACT_ACCELL));
    float travel_acceleration = eeprom_read_float((float*)(EEPROM_UVLO_TRAVEL_ACCELL));
    // accelerations are usually ordinary numbers, no need to keep extensive amount of decimal places
    enquecommandf_P(PSTR("M204 P%-.1f R%-.1f T%-.1f"), acceleration, retract_acceleration, travel_acceleration);

    // Unretract.
    enquecommandf_P(G1_E_F2700, default_retraction);
    // Recover final E axis position and mode
    float pos_e = eeprom_read_float((float*)(EEPROM_UVLO_CURRENT_POSITION_E));
    enquecommandf_P(PSTR("G92 E%-.3f"), pos_e);
    if (eeprom_read_byte((uint8_t*)EEPROM_UVLO_E_ABS))
        enquecommand_P(PSTR("M82")); //E axis abslute mode
    // Set the feedrates saved at the power panic.
    enquecommandf_P(PSTR("G1 F%d"), feedrate_rec);
    enquecommandf_P(MSG_M220, feedmultiply_rec);
    // Set the fan speed saved at the power panic.
    enquecommandf_P(PSTR("M106 S%u"), fan_speed_rec);

    // SD: Position in file, USB: g-code line number
    uint32_t position = eeprom_read_dword((uint32_t*)(EEPROM_FILE_POSITION));
    if (saved_printing_type == PowerPanic::PRINT_TYPE_SD)
    {
        // Set a position in the file.
        enquecommandf_P(PSTR("M26 S%lu"), position);
    }
    else if (saved_printing_type == PowerPanic::PRINT_TYPE_HOST)
    {
        // Set line number
        enquecommandf_P(PSTR("M110 N%lu"), position);
    }

    enquecommand_P(PSTR("G4 S0"));
    enquecommand_P(PSTR("PRUSA uvlo"));
}

#endif //UVLO_SUPPORT
