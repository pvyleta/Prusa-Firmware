//! @file
//! @date Jun 10, 2019
//! @author Marek Bel

#ifndef FIRMWARE_FIRST_LAY_CAL_H_
#define FIRMWARE_FIRST_LAY_CAL_H_
#include <stdint.h>

static constexpr uint8_t LAY1CAL_GROUPS = 10;         //!< groups of stripes and a patch, from the left to the right
static constexpr uint8_t LAY1CAL_STEPS_PER_GROUP = 5; //!< 1 for the stripes, 4 for the patch
static constexpr uint8_t LAY1CAL_STEPS = LAY1CAL_GROUPS * LAY1CAL_STEPS_PER_GROUP;

void lay1cal_wait_preheat();
[[nodiscard]] bool lay1cal_load_filament(uint8_t filament);
void lay1cal_intro_line(bool extraPurgeNeeded);
void lay1cal_pattern(uint8_t step);
void lay1cal_finish();

#endif /* FIRMWARE_FIRST_LAY_CAL_H_ */
