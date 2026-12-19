//! @file
//! @brief PSTR() strings in a mergeable section, so the linker keeps one copy of each string.
//!
//! Included in every C and C++ file of the firmware by CMakeLists.txt (-include).
//!
//! avr-libc's PSTR() puts every string literal in its own .progmem.data object. The linker
//! cannot fold identical strings or strings that are the tail of a longer one ("ok\n" and
//! " ok\n"), which costs about 400 B on MK3S. Here PSTR() uses a section with the "aMS" flags
//! (allocated, mergeable, strings of 1-byte chars), like .rodata.str1.1 on other targets.
//! The section name keeps the .progmem prefix, so the linker script still places it in the
//! low 64 KB of flash with the other PROGMEM data.
//!
//! GCC has no attribute for section flags, so the flags are written into the name and the
//! ";" (the AVR assembler's comment character) hides the flags GCC appends itself.
//!
//! Rules for strings in this section (both hold for every PSTR() in the firmware):
//! - No embedded '\0': the linker splits the section at each '\0' and may move the pieces apart.
//! - Two PSTR() pointers may be equal (or one may point into the other) when the texts match,
//!   so compare PSTR() strings by content, never by address.
//!
//! A PSTR() inside a function with vague linkage (a non-static inline function, a template)
//! loses the section under LTO and lands in .rodata, which the AVR linker script copies to RAM.
//! Make such functions static. The build checks for it: see check_pstr_ram in CMakeLists.txt.
#pragma once
#ifndef __ASSEMBLER__
#include <avr/pgmspace.h>
#undef PSTR
#define PSTR(s) (__extension__({ \
    static const char __c[] __attribute__((section(".progmem.pstr,\"aMS\",@progbits,1;"))) = (s); \
    &__c[0]; }))
#endif
