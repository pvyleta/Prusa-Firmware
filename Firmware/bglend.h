// RAM that the binary G-code converter (M1100, build option BGCODE, bgcode_sd.cpp) may borrow while it runs:
// buffers that are idle while the printer stands still, or that can be rebuilt afterwards. Tagged buffers all go
// to .noinit, which the link places right after .bss, next to the free stack, so that together they are one
// contiguous block. bgcode_sd.cpp zeroes them at start-up, as .bss would be.
#pragma once
#ifdef BGCODE
#define BG_LEND __attribute__((section(".noinit.bglend")))
#else
#define BG_LEND
#endif

#ifdef BGCODE
// how a lent buffer comes back: as it is (nothing reads it before writing it), zeroed (lent only while all
// zero), or saved to the card and read back
enum { BG_IDLE, BG_ZERO, BG_SAVE };
typedef void (*bg_lend_fn)(const void *p, unsigned n, unsigned char kind);
#ifdef __cplusplus
extern "C" {
#endif
void fts_bg_lend(bg_lend_fn f);  // fts_core.c, the shaper's delay lines and queue (pipeline empty)
void lang_bg_lend(bg_lend_fn f); // language.c, txt_ram()'s buffers
#ifdef __cplusplus
}
#endif
void st_bg_lend(bg_lend_fn f);  // stepper.cpp, the event queues and the done queue
#endif
