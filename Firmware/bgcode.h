// Binary G-code (.bgcode) to plain G-code converter for the 8-bit MK3 (proof of concept).
//
// PrusaSlicer compresses G-code blocks with heatshrink (4 KB window) on top of MeatPack. The window does not
// fit in RAM: the decoder keeps the last `ring` bytes of MeatPacked data in RAM and also writes them to a
// contiguous temp file, from which older back-references read just the bytes they need. Each decoded byte
// goes straight through the MeatPack decoder into the output file, in one pass.
// The RAM it works in is lent by the caller (the idle planner buffer), so it costs no static RAM.
#pragma once
#include <stdint.h>

// BG_GENERIC 1: also the general decoder (any heatshrink / MeatPack combination, a 2..7 slot window with the
// rest of it in a temp file). 0 (firmware default): only PrusaSlicer's format (heatshrink 12/4 + MeatPack with
// comments) with the whole 4 KB window in RAM; anything else is ERR_UNSUPPORTED.
#ifndef BG_GENERIC
#ifdef __AVR__
#define BG_GENERIC 0
#else
#define BG_GENERIC 1
#endif
#endif

namespace bgcode {

enum Result : uint8_t {
    OK = 0,
    ERR_READ,        // input read failed / file truncated
    ERR_WRITE,       // output or temp write failed
    ERR_FORMAT,      // not a bgcode file or broken block
    ERR_CRC,         // block checksum mismatch
    ERR_UNSUPPORTED, // compression/encoding not supported (e.g. Deflate G-code)
    ERR_ABORT,       // io_progress() asked to stop
    ERR_STACK,       // conversion mode: the stack reached the lent RAM
    // firmware glue (bgcode_sd.cpp)
    ERR_RAM,         // the RAM to lend is not free
    ERR_SPACE,       // the output (or the temp file) could not be created: card full or fragmented
    ERR_BUSY,        // printing, or the SD card not ready
    ERR_OPEN,        // the .bgcode could not be opened
};

static const uint8_t MAX_SLOTS = 8;

struct Ram {
    uint8_t *in;                 // 512 B input buffer
    uint8_t *slot[MAX_SLOTS];    // 512 B ring slots (window = nslots * 512 bytes)
    uint8_t nslots;              // 2..MAX_SLOTS
    uint8_t *out;                // text buffer for the fast path (8 slots = whole window), or nullptr
    uint16_t out_size;           // 256 or 512
};

struct Stats {
    uint32_t in_reads, tmp_writes, miss_reads, out_bytes, gcode_blocks;
    bool checked; // the file has block checksums (and they matched, if the result is OK)
};

Result convert(const Ram &ram, uint32_t in_size, uint16_t tmp_blocks, Stats *stats);

// Platform hooks (firmware: bgcode_sd.cpp, host test: prototype/bgcode/host.cpp).
bool io_in_read(uint32_t block, uint8_t *dst);              // 512 B of the input file at block*512
#ifdef __AVR__
bool io_in_read_crc(uint32_t block, uint8_t *dst, uint32_t *crc); // the same, and *crc updated over all 512 B
#endif
bool io_tmp_write(uint16_t block, const uint8_t *src);      // 512 B temp block
bool io_tmp_peek(uint16_t block, uint16_t off, uint8_t n, uint8_t *dst); // n <= 16 bytes of a temp block
bool io_out_write(const uint8_t *src, uint16_t n);          // append G-code text
bool io_progress(uint32_t in_pos);                          // keep the printer alive; false = abort

} // namespace bgcode
