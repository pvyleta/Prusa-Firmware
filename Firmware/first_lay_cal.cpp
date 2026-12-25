//! @file
//! @date Jun 10, 2019
//! @author Marek Bel
//! @brief First layer (Z offset) calibration

#include "first_lay_cal.h"
#include "Configuration_var.h"
#include "Marlin.h"
#include "eeprom.h"
#include "messages.h"
#include "cmdqueue.h"
#include "mmu2.h"
#include <avr/eeprom.h>
#include <avr/pgmspace.h>
#include <math.h>

// The pattern, seen from the front of the printer (one group of LAY1CAL_GROUPS):
//
//    | +---+ +---+      4 stripes along Y, 6 mm apart
//    | |   | |   |
//    | |   | |   |
//    | |   +-+   |
//    | |         |
//    | |  #######|      a solid patch in front of them, then on to the next group on the right
//    +-+  #######+--
//
// It is one line from the first group to the last. While the stripes of a group are printed, the bed brings the
// patches printed before to the front, where the nozzle does not hide them. All moves are relative.
static constexpr float layer_height = 0.2f;
static constexpr float stripe_length = 60;
static constexpr float stripe_pitch = 6;
static constexpr float patch_width = 3 * stripe_pitch;
static constexpr float patch_gap = 3;        // between the patch and the stripes behind it
static constexpr float start_x = 5;          // the first stripe is at start_x + stripe_pitch
static constexpr float patch_y = 10;         // front edge of the patches
static constexpr uint8_t patch_pairs = 4;    // pairs of lines enqueued at once: 16 commands, what the queue holds
static constexpr float patch_lines = 2 * patch_pairs * (LAY1CAL_STEPS_PER_GROUP - 1);
static_assert(start_x + LAY1CAL_GROUPS * (stripe_pitch + patch_width) <= X_MAX_POS - 5, "the pattern does not fit the bed");

static float __attribute__((noinline)) extrusion_width() {
    return (eeprom_read_word((uint16_t*)EEPROM_NOZZLE_DIAMETER_uM) + 20) / 1000.f;
}

//! @brief Enqueue a printed line
//! @param axis 'X' or 'Y'
//! @param length in mm, signed
//! @param flow 1 for a line of the normal width, more to purge
static void __attribute__((noinline)) lay1cal_line(char axis, float length, uint8_t flow = 1) {
    constexpr float filament_area = M_PI * 1.75 * 1.75 / 4;
    const float e = fabs(length) * flow
        * (extrusion_width() * float(layer_height / filament_area) - float(layer_height * layer_height * (1 - M_PI / 4) / filament_area));
    enquecommandf_P(PSTR("G1%c%.4fE%.4f"), axis, length, e);
}

//! @brief Distance of the lines of the patch
static float patch_spacing() {
    return extrusion_width() - float(layer_height * (1 - M_PI / 4));
}

// Common code extracted into one function to reduce code size
static void lay1cal_common_enqueue_loop(const char * const * cmd_sequence, const uint8_t steps) {
    for (uint8_t i = 0; i < steps; ++i)
    {
        void * const pgm_ptr = pgm_read_ptr(cmd_sequence + i);

        // M702 is currently only used with MMU enabled
        if (pgm_ptr == MSG_M702 && !MMU2::mmu2.Enabled()) {
            continue;
        }

        enquecommand_P(static_cast<char*>(pgm_ptr));
    }
}

//! @brief Wait for preheat
void lay1cal_wait_preheat()
{
    static const char preheat_cmd_2[] PROGMEM = "M190";
    static const char preheat_cmd_3[] PROGMEM = "M109";
    static const char preheat_cmd_4[] PROGMEM = "G28";
    static const char preheat_cmd_5[] PROGMEM = "M204S1000"; //set acceleration

    static const char * const preheat_cmd[] PROGMEM =
    {
        MSG_M107,
        preheat_cmd_2,
        preheat_cmd_3,
        preheat_cmd_4,
        MSG_M83, // use relative distances for extrusion
        preheat_cmd_5
    };

    lay1cal_common_enqueue_loop(preheat_cmd, sizeof(preheat_cmd)/sizeof(preheat_cmd[0]));
}

//! @brief Load filament
//! @param cmd_buffer character buffer needed to format gcodes
//! @param filament filament to use (applies for MMU only)
//! @returns true if extra purge distance is needed in case of MMU prints (after a toolchange), otherwise false
bool lay1cal_load_filament(uint8_t filament)
{
    if (MMU2::mmu2.Enabled())
    {
        enquecommand_P(PSTR("G1Y-3F1000"));
        enquecommand_P(PSTR("G1Z0.4"));

        uint8_t currentTool = MMU2::mmu2.get_current_tool();
        if(currentTool == filament ){
            // already have the correct tool loaded - do nothing
            return false;
        } else if( currentTool != (uint8_t)MMU2::FILAMENT_UNKNOWN){
            // some other slot is loaded, perform an unload first
            enquecommand_P(MSG_M702);
        }
        // perform a toolchange
        enquecommandf_P(PSTR("T%d"), filament);
        return true;
    }
    return false;
}

//! @brief Print the purge line, up to the front left corner of the pattern
//!
//! It runs from the front left corner along the left edge to the back and returns as a line of the normal width.
//! With an MMU it runs along the front edge.
//! @param extraPurgeNeeded false if the first MMU-related "G1 E29" have to be skipped because the nozzle is already full of filament
void lay1cal_intro_line(bool extraPurgeNeeded)
{
    static constexpr float purge_x = 1;
    static constexpr float purge_thin = 60, purge_thick = 130; // mm
    if (MMU2::mmu2.Enabled())
    {
        static const char cmd_intro_mmu_1[] PROGMEM = "G1X55E29F1073";
        static const char cmd_intro_mmu_2[] PROGMEM = "G1X5E29F1800";
        static const char cmd_intro_mmu_3[] PROGMEM = "G1X55E8F2000";
        static const char cmd_intro_mmu_4[] PROGMEM = "G1Z0.3F1000";
        static const char cmd_intro_mmu_5[] PROGMEM = "G1X240E25F2200";
        static const char cmd_intro_mmu_6[] PROGMEM = "G1Y-2F1000";
        static const char cmd_intro_mmu_7[] PROGMEM = "G1X44E8F1400";
        static const char * const cmd_intro_mmu[] PROGMEM =
        {
            // first 2 items are only relevant if filament was not loaded - i.e. extraPurgeNeeded == true
            cmd_intro_mmu_1,
            cmd_intro_mmu_2,
            cmd_intro_mmu_3,
            cmd_intro_mmu_4,
            cmd_intro_mmu_5,
            cmd_intro_mmu_6,
            cmd_intro_mmu_7,
        };
        const uint8_t skip = extraPurgeNeeded ? 0 : 2;
        lay1cal_common_enqueue_loop(cmd_intro_mmu + skip, sizeof(cmd_intro_mmu)/sizeof(cmd_intro_mmu[0]) - skip);
    }
    else
    {
        enquecommand_P(PSTR("G1X1F7200")); // purge_x
    }
    enquecommand_P(PSTR("G1Z0.2F1080")); // layer_height, and the speed of the whole pattern
    enquecommand_P(MSG_G91); //enable relative XYZ
    if (MMU2::mmu2.Enabled())
    {
        lay1cal_line('X', start_x - 44);
        lay1cal_line('Y', patch_y + 2);
    }
    else
    {
        lay1cal_line('Y', purge_thin, 4);
        lay1cal_line('Y', purge_thick, 8);
        lay1cal_line('X', start_x - purge_x);
        lay1cal_line('Y', patch_y - (Y_MIN_POS + purge_thin + purge_thick));
    }
}

//! @brief Print a part of the pattern, 16 commands at most
//! @param step 0 to LAY1CAL_STEPS - 1
void lay1cal_pattern(uint8_t step)
{
    const float spacing = patch_spacing();
    if (step % LAY1CAL_STEPS_PER_GROUP == 0)
    {
        // Stripes, from the front right corner of the patch before to the back right corner of the next one
        constexpr float outer = stripe_length + patch_gap;
        lay1cal_line('X', stripe_pitch);
        lay1cal_line('Y', outer + patch_lines * spacing);
        lay1cal_line('X', stripe_pitch);
        lay1cal_line('Y', -stripe_length);
        lay1cal_line('X', stripe_pitch);
        lay1cal_line('Y', stripe_length);
        lay1cal_line('X', stripe_pitch);
        lay1cal_line('Y', -outer);
    }
    else
    {
        for (uint8_t i = 0; i < 2 * patch_pairs; i++)
        {
            lay1cal_line('X', (i & 1) ? patch_width : -patch_width);
            lay1cal_line('Y', -spacing);
        }
    }
}

void lay1cal_finish()
{
    static const char cmd_cal_finish_3[] PROGMEM = "G1E-0.075F2100"; // Retract
    static const char cmd_cal_finish_4[] PROGMEM = "M140S0";         // Turn off bed heater
    static const char cmd_cal_finish_5[] PROGMEM = "G1Z10F1300";     // Lift Z
    static const char cmd_cal_finish_6[] PROGMEM = "G1X10Y180F4000"; // Go to parking position
    static const char cmd_cal_finish_8[] PROGMEM = "M104S0";         // Turn off hotend heater

    static const char * const cmd_cal_finish[] PROGMEM =
    {
        MSG_G90,          // Set to Absolute Positioning
        MSG_M107,         // Turn off printer fan
        cmd_cal_finish_3, // Retract
        cmd_cal_finish_4, // Turn off bed heater
        cmd_cal_finish_5, // Lift Z
        cmd_cal_finish_6, // Go to parking position
        MSG_M702,         // Unload filament (MMU only)
        cmd_cal_finish_8, // Turn off hotend heater
        MSG_M84           // Disable stepper motors
    };

    lay1cal_common_enqueue_loop(cmd_cal_finish, (sizeof(cmd_cal_finish)/sizeof(cmd_cal_finish[0])));
}
