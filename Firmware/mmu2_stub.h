/// @file
/// Stand-in for mmu2.h used when the firmware is built without MMU support
/// (CMake option MMU_SUPPORT=OFF). The MMU is reported as never enabled, so
/// the printer behaves as one with the MMU disabled and the compiler drops
/// every MMU-only code path.
#pragma once

#include <stdint.h>
#include "mmu2_state.h"
#include "mmu2/error_codes.h"
#include "mmu2/buttons.h"

namespace MMU2 {

enum : uint8_t {
    FILAMENT_UNKNOWN = 0xffU
};

struct Version {
    uint8_t major, minor, build;
};

class MMU2 {
public:
    enum ResetForm : uint8_t {
        Software = 0,
        ResetPin = 1,
        CutThePower = 2,
        EraseEEPROM = 42,
    };

    void Start() {}
    void Stop() {}
    void Status() {}
    void Reset(ResetForm) {}
    void mmu_loop() {}

    static constexpr xState State() { return xState::Stopped; }
    static constexpr bool Enabled() { return false; }
    static constexpr bool MMU_PRINT_SAVED() { return false; }
    static constexpr bool FindaDetectsFilament() { return false; }
    static constexpr uint8_t get_current_tool() { return FILAMENT_UNKNOWN; }
    static constexpr uint8_t get_tool_change_tool() { return FILAMENT_UNKNOWN; }
    static constexpr Version GetMMUFWVersion() { return { 0, 0, 0 }; }
    static constexpr uint16_t ToolChangeCounter() { return 0; }
    static constexpr uint16_t TMCFailures() { return 0; }
    void ClearToolChangeCounter() {}
    void ClearTMCFailures() {}

    bool tool_change(uint8_t) { return false; }
    bool tool_change(char, uint8_t) { return false; }
    bool unload() { return false; }
    bool load_filament(uint8_t) { return false; }
    bool load_filament_to_nozzle(uint8_t) { return false; }
    bool eject_filament(uint8_t, bool = true) { return false; }
    bool cut_filament(uint8_t, bool = true) { return false; }
    bool loading_test(uint8_t) { return false; }
    bool set_filament_type(uint8_t, uint8_t) { return false; }
    bool ReadRegister(uint8_t) { return false; }
    bool WriteRegister(uint8_t, uint16_t) { return false; }

    static constexpr Buttons GetPrinterButtonOperation() { return Buttons::NoButton; }
    void ClearPrinterButtonOperation() {}
    void InvokeErrorScreen(ErrorCode) {}
};

inline MMU2 mmu2;

} // namespace MMU2
