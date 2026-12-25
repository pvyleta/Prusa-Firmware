#pragma once

namespace PowerPanic {
enum PowerPanicFlag : uint8_t {
    NO_PENDING_RECOVERY = 0,
    PENDING_RECOVERY = 1, // First power panic, print state is saved in EEPROM
    PENDING_RECOVERY_RETRY = 2, // Power outage occured during recovery, print is still saved in EEPROM
};

// Types of printjobs possible when power panic is triggered
enum PrintType : uint8_t {
    PRINT_TYPE_SD = 0,
    PRINT_TYPE_HOST = 1,
    PRINT_TYPE_NONE = 2,
};
} // namespace PowerPanic

void uvlo_();
void recover_print(uint8_t automatic);
void setup_uvlo_interrupt();

#ifdef FAST_POWER_PANIC
/// Moves the record of the last power failure from the external flash to the EEPROM and erases the flash
/// for the next one. Once at start-up, before anything reads EEPROM_UVLO.
void uvlo_load_record();
#endif //FAST_POWER_PANIC
