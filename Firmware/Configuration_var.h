// Include the printer's variant configuration header
#pragma once

// This is set by the cmake build to be able to take control of
// the variant header without breaking existing build mechanisms.
#ifndef CMAKE_CONTROL
#include "Configuration_prusa.h"
#else
#include FW_VARIANT
#endif

// Build switches from CMakeLists.txt that compile out features of the variant header
// (all on by default, as in stock).
#ifdef CRASH_DUMP_DISABLED // CRASH_DUMP=OFF: no crash dumps to the external flash (D20/D21/D22, menu)
#undef XFLASH_DUMP
#undef MENU_DUMP
#undef EMERGENCY_DUMP
#endif
#ifdef MEMORY_DCODES_DISABLED // MEMORY_DCODES=OFF: no D2/D3/D6 memory debug G-codes
#undef DEBUG_DCODE2
#undef DEBUG_DCODE3
#undef DEBUG_DCODE6
#endif
