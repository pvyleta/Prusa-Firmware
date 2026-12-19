#include "mmu2_error_converter.h"
#include "mmu2/error_codes.h"
#include "mmu2/errors_list.h"
#include "language.h"
#include <stdio.h>

namespace MMU2 {

static ButtonOperations buttonSelectedOperation = ButtonOperations::NoOperation;

// we don't have a constexpr find_if in C++17/STL yet
template <class InputIt, class UnaryPredicate>
constexpr InputIt find_if_cx(InputIt first, InputIt last, UnaryPredicate p) {
    for (; first != last; ++first) {
        if (p(*first)) {
            return first;
        }
    }
    return last;
}

// Making a constexpr FindError should instruct the compiler to optimize the PrusaErrorCodeIndex
// in such a way that no searching will ever be done at runtime.
// A call to FindError then compiles to a single instruction even on the AVR.
static constexpr uint8_t FindErrorIndex(uint16_t pec) {
    constexpr uint16_t errorCodesSize = sizeof(errorCodes) / sizeof(errorCodes[0]);
    constexpr const auto *errorCodesEnd = errorCodes + errorCodesSize;
    const auto *i = find_if_cx(errorCodes, errorCodesEnd, [pec](uint16_t ed){ return ed == pec; });
    return (i != errorCodesEnd) ? (i-errorCodes) : (errorCodesSize - 1);
}

// check that the searching algorithm works
static_assert(FindErrorIndex(ERR_MECHANICAL_FINDA_DIDNT_TRIGGER) == 0);
static_assert(FindErrorIndex(ERR_MECHANICAL_FINDA_FILAMENT_STUCK) == 1);
static_assert(FindErrorIndex(ERR_MECHANICAL_FSENSOR_DIDNT_TRIGGER) == 2);
static_assert(FindErrorIndex(ERR_MECHANICAL_FSENSOR_FILAMENT_STUCK) == 3);

constexpr ErrorCode operator&(ErrorCode a, ErrorCode b) {
    return (ErrorCode)((uint16_t)a & (uint16_t)b);
}

constexpr bool ContainsBit(ErrorCode ec, ErrorCode mask) {
    return (uint16_t)ec & (uint16_t)mask;
}

// Error codes reported by the MMU that map 1:1 to a Prusa error (index into errorCodes[]).
// A table and a loop instead of a switch: same result, less flash.
struct ErrorCodeMapItem {
    uint16_t ec;
    uint8_t index;
};
static const ErrorCodeMapItem errorCodeMap[] PROGMEM = {
    { (uint16_t)ErrorCode::FINDA_DIDNT_SWITCH_ON, FindErrorIndex(ERR_MECHANICAL_FINDA_DIDNT_TRIGGER) },
    { (uint16_t)ErrorCode::FINDA_DIDNT_SWITCH_OFF, FindErrorIndex(ERR_MECHANICAL_FINDA_FILAMENT_STUCK) },
    { (uint16_t)ErrorCode::FSENSOR_DIDNT_SWITCH_ON, FindErrorIndex(ERR_MECHANICAL_FSENSOR_DIDNT_TRIGGER) },
    { (uint16_t)ErrorCode::FSENSOR_DIDNT_SWITCH_OFF, FindErrorIndex(ERR_MECHANICAL_FSENSOR_FILAMENT_STUCK) },
    { (uint16_t)ErrorCode::FSENSOR_TOO_EARLY, FindErrorIndex(ERR_MECHANICAL_FSENSOR_TOO_EARLY) },
    { (uint16_t)ErrorCode::FINDA_FLICKERS, FindErrorIndex(ERR_MECHANICAL_INSPECT_FINDA) },
    { (uint16_t)ErrorCode::LOAD_TO_EXTRUDER_FAILED, FindErrorIndex(ERR_MECHANICAL_LOAD_TO_EXTRUDER_FAILED) },
    { (uint16_t)ErrorCode::FILAMENT_EJECTED, FindErrorIndex(ERR_SYSTEM_FILAMENT_EJECTED) },
    { (uint16_t)ErrorCode::FILAMENT_CHANGE, FindErrorIndex(ERR_SYSTEM_FILAMENT_CHANGE) },
    { (uint16_t)ErrorCode::STALLED_PULLEY, FindErrorIndex(ERR_MECHANICAL_PULLEY_CANNOT_MOVE) },
    { (uint16_t)ErrorCode::MOVE_PULLEY_FAILED, FindErrorIndex(ERR_MECHANICAL_PULLEY_CANNOT_MOVE) },
    { (uint16_t)ErrorCode::HOMING_SELECTOR_FAILED, FindErrorIndex(ERR_MECHANICAL_SELECTOR_CANNOT_HOME) },
    { (uint16_t)ErrorCode::MOVE_SELECTOR_FAILED, FindErrorIndex(ERR_MECHANICAL_SELECTOR_CANNOT_MOVE) },
    { (uint16_t)ErrorCode::HOMING_IDLER_FAILED, FindErrorIndex(ERR_MECHANICAL_IDLER_CANNOT_HOME) },
    { (uint16_t)ErrorCode::MOVE_IDLER_FAILED, FindErrorIndex(ERR_MECHANICAL_IDLER_CANNOT_MOVE) },
    { (uint16_t)ErrorCode::MMU_NOT_RESPONDING, FindErrorIndex(ERR_CONNECT_MMU_NOT_RESPONDING) },
    { (uint16_t)ErrorCode::PROTOCOL_ERROR, FindErrorIndex(ERR_CONNECT_COMMUNICATION_ERROR) },
    { (uint16_t)ErrorCode::FILAMENT_ALREADY_LOADED, FindErrorIndex(ERR_SYSTEM_FILAMENT_ALREADY_LOADED) },
    { (uint16_t)ErrorCode::INVALID_TOOL, FindErrorIndex(ERR_SYSTEM_INVALID_TOOL) },
    { (uint16_t)ErrorCode::QUEUE_FULL, FindErrorIndex(ERR_SYSTEM_QUEUE_FULL) },
    { (uint16_t)ErrorCode::VERSION_MISMATCH, FindErrorIndex(ERR_SYSTEM_FW_UPDATE_NEEDED) },
    { (uint16_t)ErrorCode::INTERNAL, FindErrorIndex(ERR_SYSTEM_FW_RUNTIME_ERROR) },
    { (uint16_t)ErrorCode::FINDA_VS_EEPROM_DISREPANCY, FindErrorIndex(ERR_SYSTEM_UNLOAD_MANUALLY) },
    { (uint16_t)ErrorCode::MCU_UNDERVOLTAGE_VCC, FindErrorIndex(ERR_ELECTRICAL_MMU_MCU_ERROR) },
};

// TMC driver errors: the first driver bit found (pulley, selector, idler) selects the driver, then
// the first matching flag in this order selects the error. errorCodes[] lists every error for the
// three drivers next to each other (pulley, selector, idler), so the index is base + driver.
static const uint16_t tmcDriverBits[3] PROGMEM = {
    (uint16_t)ErrorCode::TMC_PULLEY_BIT, (uint16_t)ErrorCode::TMC_SELECTOR_BIT, (uint16_t)ErrorCode::TMC_IDLER_BIT
};
struct TmcFlagItem {
    uint16_t mask;
    uint8_t baseIndex;
};
static constexpr TmcFlagItem tmcFlags[6] PROGMEM = {
    { (uint16_t)ErrorCode::TMC_IOIN_MISMATCH, FindErrorIndex(ERR_ELECTRICAL_TMC_PULLEY_DRIVER_ERROR) },
    { (uint16_t)ErrorCode::TMC_RESET, FindErrorIndex(ERR_ELECTRICAL_TMC_PULLEY_DRIVER_RESET) },
    { (uint16_t)ErrorCode::TMC_UNDERVOLTAGE_ON_CHARGE_PUMP, FindErrorIndex(ERR_ELECTRICAL_TMC_PULLEY_UNDERVOLTAGE_ERROR) },
    { (uint16_t)ErrorCode::TMC_SHORT_TO_GROUND, FindErrorIndex(ERR_ELECTRICAL_TMC_PULLEY_DRIVER_SHORTED) },
    { (uint16_t)ErrorCode::TMC_OVER_TEMPERATURE_WARN, FindErrorIndex(ERR_TEMPERATURE_WARNING_TMC_PULLEY_TOO_HOT) },
    { (uint16_t)ErrorCode::TMC_OVER_TEMPERATURE_ERROR, FindErrorIndex(ERR_TEMPERATURE_TMC_PULLEY_OVERHEAT_ERROR) },
};
static constexpr uint8_t tmcSelftestBaseIndex = FindErrorIndex(ERR_ELECTRICAL_MMU_PULLEY_SELFTEST_FAILED);

// The base + driver layout must hold for every TMC error, or the loop below reports the wrong one.
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_SELECTOR_DRIVER_ERROR) == tmcFlags[0].baseIndex + 1);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_IDLER_DRIVER_ERROR) == tmcFlags[0].baseIndex + 2);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_SELECTOR_DRIVER_RESET) == tmcFlags[1].baseIndex + 1);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_IDLER_DRIVER_RESET) == tmcFlags[1].baseIndex + 2);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_SELECTOR_UNDERVOLTAGE_ERROR) == tmcFlags[2].baseIndex + 1);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_IDLER_UNDERVOLTAGE_ERROR) == tmcFlags[2].baseIndex + 2);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_SELECTOR_DRIVER_SHORTED) == tmcFlags[3].baseIndex + 1);
static_assert(FindErrorIndex(ERR_ELECTRICAL_TMC_IDLER_DRIVER_SHORTED) == tmcFlags[3].baseIndex + 2);
static_assert(FindErrorIndex(ERR_TEMPERATURE_WARNING_TMC_SELECTOR_TOO_HOT) == tmcFlags[4].baseIndex + 1);
static_assert(FindErrorIndex(ERR_TEMPERATURE_WARNING_TMC_IDLER_TOO_HOT) == tmcFlags[4].baseIndex + 2);
static_assert(FindErrorIndex(ERR_TEMPERATURE_TMC_SELECTOR_OVERHEAT_ERROR) == tmcFlags[5].baseIndex + 1);
static_assert(FindErrorIndex(ERR_TEMPERATURE_TMC_IDLER_OVERHEAT_ERROR) == tmcFlags[5].baseIndex + 2);
static_assert(FindErrorIndex(ERR_ELECTRICAL_MMU_SELECTOR_SELFTEST_FAILED) == tmcSelftestBaseIndex + 1);
static_assert(FindErrorIndex(ERR_ELECTRICAL_MMU_IDLER_SELFTEST_FAILED) == tmcSelftestBaseIndex + 2);

uint8_t PrusaErrorCodeIndex(ErrorCode ec) {
    for (const auto &item : errorCodeMap) {
        if (pgm_read_word(&item.ec) == (uint16_t)ec) {
            return pgm_read_byte(&item.index);
        }
    }

    // Electrical issues which can be detected somehow, then TMC-related errors - multiple of these
    // can occur at once: the first one found is reported (usually the fact that one TMC has an issue
    // is serious enough). The order of the checks prioritizes the errors being reported to the user.
    for (uint8_t driver = 0; driver < 3; ++driver) {
        if (ContainsBit(ec, (ErrorCode)pgm_read_word(&tmcDriverBits[driver]))) {
            if ((ec & ErrorCode::MMU_SOLDERING_NEEDS_ATTENTION) == ErrorCode::MMU_SOLDERING_NEEDS_ATTENTION) {
                return tmcSelftestBaseIndex + driver;
            }
            for (const auto &flag : tmcFlags) {
                if (ContainsBit(ec, (ErrorCode)pgm_read_word(&flag.mask))) {
                    return pgm_read_byte(&flag.baseIndex) + driver;
                }
            }
            break;
        }
    }

    // if nothing got caught, return a generic error
    return FindErrorIndex(ERR_OTHER_UNKNOWN_ERROR);
}

uint16_t PrusaErrorCode(uint8_t i) {
    return pgm_read_word(errorCodes + i);
}

const char *PrusaErrorTitle(uint8_t i) {
    return (const char *)pgm_read_ptr(errorTitles + i);
}

const char *PrusaErrorDesc(uint8_t i) {
    return (const char *)pgm_read_ptr(errorDescs + i);
}

uint8_t PrusaErrorButtons(uint8_t i) {
    return pgm_read_byte(errorButtons + i);
}

const char *PrusaErrorButtonTitle(uint8_t bi) {
    // -1 represents the hidden NoOperation button which is not drawn in any way
    return (const char *)pgm_read_ptr(btnOperation + bi - 1);
}

const char *PrusaErrorButtonMore() {
    return MSG_BTN_MORE;
}

Buttons ButtonPressed(ErrorCode ec) {
    if (buttonSelectedOperation == ButtonOperations::NoOperation) {
        return Buttons::NoButton; // no button
    }

    const auto result = ButtonAvailable(ec);
    buttonSelectedOperation = ButtonOperations::NoOperation; // Reset operation
    return result;
}

// The responses which occur in MMU error dialogs: for each error, which button (or printer-side
// action) each operation maps to. Based on Prusa-Error-Codes errors_list.h.
// Each rule is up to two {operation, button} pairs, one byte each (operation << 4 | button).
#define BTN_PAIR(op, btn) (uint8_t)(((uint8_t)ButtonOperations::op << 4) | (uint8_t)Buttons::btn)
static constexpr uint8_t BTN_NONE = 0xff; // matches no operation (operations are 0..9)
enum ButtonRule : uint8_t {
    BR_None,
    BR_Retry,
    BR_TuneRetry,
    BR_ContinueMiddle,
    BR_LoadEject,
    BR_ContinueLeftReset,
    BR_Reset,
    BR_DisableReset,
    BR_UnloadContinue,
    BR_StopReset,
    BR_Count
};
static const uint8_t buttonRulePairs[BR_Count][2] PROGMEM = {
    /* BR_None */              { BTN_NONE, BTN_NONE },
    /* BR_Retry */             { BTN_PAIR(Retry, Middle), BTN_NONE }, // "Repeat action"
    /* BR_TuneRetry */         { BTN_PAIR(Tune, TuneMMU), BTN_PAIR(Retry, Middle) }, // Tune Stallguard threshold, "Repeat action"
    /* BR_ContinueMiddle */    { BTN_PAIR(Continue, Middle), BTN_NONE }, // user solved the problem by hand
    /* BR_LoadEject */         { BTN_PAIR(Load, Load), BTN_PAIR(Eject, Eject) },
    /* BR_ContinueLeftReset */ { BTN_PAIR(Continue, Left), BTN_PAIR(ResetMMU, ResetMMU) },
    /* BR_Reset */             { BTN_PAIR(ResetMMU, ResetMMU), BTN_NONE },
    /* BR_DisableReset */      { BTN_PAIR(DisableMMU, DisableMMU), BTN_PAIR(ResetMMU, ResetMMU) },
    /* BR_UnloadContinue */    { BTN_PAIR(Unload, Left), BTN_PAIR(Continue, Right) },
    /* BR_StopReset */         { BTN_PAIR(StopPrint, StopPrint), BTN_PAIR(ResetMMU, ResetMMU) },
};
#undef BTN_PAIR

static constexpr ButtonRule ButtonRuleFor(uint16_t pec) {
    switch (pec) {
    case ERR_MECHANICAL_FINDA_DIDNT_TRIGGER:
    case ERR_MECHANICAL_FINDA_FILAMENT_STUCK:
    case ERR_MECHANICAL_FSENSOR_DIDNT_TRIGGER:
    case ERR_MECHANICAL_FSENSOR_FILAMENT_STUCK:
    case ERR_MECHANICAL_FSENSOR_TOO_EARLY:
    case ERR_MECHANICAL_INSPECT_FINDA:
    case ERR_MECHANICAL_SELECTOR_CANNOT_MOVE:
    case ERR_MECHANICAL_IDLER_CANNOT_MOVE:
    case ERR_MECHANICAL_PULLEY_CANNOT_MOVE:
    case ERR_SYSTEM_UNLOAD_MANUALLY:
        return BR_Retry;
    case ERR_MECHANICAL_SELECTOR_CANNOT_HOME:
    case ERR_MECHANICAL_IDLER_CANNOT_HOME:
        return BR_TuneRetry;
    case ERR_MECHANICAL_LOAD_TO_EXTRUDER_FAILED:
    case ERR_SYSTEM_FILAMENT_EJECTED:
        return BR_ContinueMiddle;
    case ERR_SYSTEM_FILAMENT_CHANGE:
        return BR_LoadEject;
    case ERR_TEMPERATURE_WARNING_TMC_PULLEY_TOO_HOT:
    case ERR_TEMPERATURE_WARNING_TMC_SELECTOR_TOO_HOT:
    case ERR_TEMPERATURE_WARNING_TMC_IDLER_TOO_HOT:
        return BR_ContinueLeftReset;
    case ERR_TEMPERATURE_TMC_PULLEY_OVERHEAT_ERROR:
    case ERR_TEMPERATURE_TMC_SELECTOR_OVERHEAT_ERROR:
    case ERR_TEMPERATURE_TMC_IDLER_OVERHEAT_ERROR:
    case ERR_ELECTRICAL_TMC_PULLEY_DRIVER_ERROR:
    case ERR_ELECTRICAL_TMC_SELECTOR_DRIVER_ERROR:
    case ERR_ELECTRICAL_TMC_IDLER_DRIVER_ERROR:
    case ERR_ELECTRICAL_TMC_PULLEY_DRIVER_RESET:
    case ERR_ELECTRICAL_TMC_SELECTOR_DRIVER_RESET:
    case ERR_ELECTRICAL_TMC_IDLER_DRIVER_RESET:
    case ERR_ELECTRICAL_TMC_PULLEY_UNDERVOLTAGE_ERROR:
    case ERR_ELECTRICAL_TMC_SELECTOR_UNDERVOLTAGE_ERROR:
    case ERR_ELECTRICAL_TMC_IDLER_UNDERVOLTAGE_ERROR:
    case ERR_ELECTRICAL_TMC_PULLEY_DRIVER_SHORTED:
    case ERR_ELECTRICAL_TMC_SELECTOR_DRIVER_SHORTED:
    case ERR_ELECTRICAL_TMC_IDLER_DRIVER_SHORTED:
    case ERR_ELECTRICAL_MMU_PULLEY_SELFTEST_FAILED:
    case ERR_ELECTRICAL_MMU_SELECTOR_SELFTEST_FAILED:
    case ERR_ELECTRICAL_MMU_IDLER_SELFTEST_FAILED:
    case ERR_SYSTEM_QUEUE_FULL:
    case ERR_SYSTEM_FW_RUNTIME_ERROR:
    case ERR_ELECTRICAL_MMU_MCU_ERROR:
        return BR_Reset;
    case ERR_CONNECT_MMU_NOT_RESPONDING:
    case ERR_CONNECT_COMMUNICATION_ERROR:
    case ERR_SYSTEM_FW_UPDATE_NEEDED:
        return BR_DisableReset;
    case ERR_SYSTEM_FILAMENT_ALREADY_LOADED:
        return BR_UnloadContinue;
    case ERR_SYSTEM_INVALID_TOOL:
        return BR_StopReset;
    default:
        return BR_None;
    }
}

// The rule of each error, indexed like errorCodes[], computed at compile time.
static constexpr uint8_t errorCodesCount = sizeof(errorCodes) / sizeof(errorCodes[0]);
struct ButtonRuleTable {
    uint8_t rule[errorCodesCount];
    constexpr ButtonRuleTable() : rule() {
        for (uint8_t i = 0; i < errorCodesCount; ++i) {
            rule[i] = ButtonRuleFor(errorCodes[i]);
        }
    }
};
static const ButtonRuleTable errorButtonRules PROGMEM = ButtonRuleTable();

Buttons ButtonAvailable(ErrorCode ec) {
    uint8_t ei = PrusaErrorCodeIndex(ec);
    const uint8_t *pairs = buttonRulePairs[pgm_read_byte(errorButtonRules.rule + ei)];
    for (uint8_t i = 0; i < 2; ++i) {
        uint8_t pair = pgm_read_byte(pairs + i);
        if ((pair >> 4) == (uint8_t)buttonSelectedOperation) {
            return (Buttons)(pair & 0x0f);
        }
    }
    return Buttons::NoButton;
}

void SetButtonResponse(ButtonOperations rsp) {
    buttonSelectedOperation = rsp;
}

} // namespace MMU2
