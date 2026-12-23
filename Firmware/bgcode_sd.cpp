// SD card glue for the binary G-code converter (bgcode.cpp), build option BGCODE (proof of concept).
//
// M1100 <8.3 name>: converts NAME.BGC in the current folder to NAME.GCO next to it. Runs only while the printer
// is idle: it borrows the idle planner block_buffer (1568 B) for its 512 B input buffer and the 1 KB window,
// like the SD sort table does. A contiguous temp file BGTMP.TMP holds each decoded block; older back-references
// read just their bytes from it with raw partial block reads (Sd2Card::readPartial), outside the SdFat cache.
#include "Marlin.h"
#ifdef BGCODE
#include "cardreader.h"
#include "planner.h"
#include "temperature.h"
#include "bgcode.h"
#include <avr/wdt.h>
#include "SdFatUtil.h"

// SdBaseFile::read() is protected (SdFile reads through its G-code filter); the converter needs raw reads.
struct BgFile : public SdBaseFile {
    using SdBaseFile::read;
};

#define BG_NOINIT __attribute__((noinit))
static BgFile *s_in BG_NOINIT;
static SdBaseFile *s_out BG_NOINIT;
static Sd2Card *s_card BG_NOINIT;
static uint32_t s_tmp_bgn BG_NOINIT;          // first raw block of the temp file
static uint32_t s_keepalive BG_NOINIT;
static bool s_lent BG_NOINIT;                 // conversion mode: interrupts and heaters off, RAM lent out
// conversion mode with contiguous files: raw block reads (no CRC16, the converter checks CRC32) and raw block
// writes that return while the card still programs the block
static bool s_in_raw BG_NOINIT, s_out_raw BG_NOINIT;
static uint32_t s_in_bgn BG_NOINIT, s_out_blk BG_NOINIT, s_out_end BG_NOINIT, s_out_bytes BG_NOINIT;
static uint32_t s_t[5] BG_NOINIT; // POC profile: ms in input reads, temp writes, back-reference reads, (unused), output
// GPIOR0 tags the code running for MK404's cycle profile (prototype/bgcode/mk404-prof.patch):
// 1 decoder, 2 input reads, 3 temp writes, 4 back-reference reads, 6 output, 7 keepalive.
// Only in builds without FTS_EVENT, whose interrupts use GPIOR0 as a save slot.
struct Tm {
    uint8_t k, tag;
    uint32_t t0;
    Tm(uint8_t k) : k(k), tag(GPIOR0), t0(_millis()) { GPIOR0 = k + 2; }
    ~Tm() { s_t[k] += _millis() - t0; GPIOR0 = tag; }
};

static void keepalive() {
    if (s_lent) {
        wdt_reset(); // nothing else runs in conversion mode
        return;
    }
    if (_millis() - s_keepalive >= 100) {
        s_keepalive = _millis();
        uint8_t tag = GPIOR0;
        GPIOR0 = 7;
        manage_heater(); // also resets the watchdog
        GPIOR0 = tag;
    }
}

namespace bgcode {
bool io_in_read(uint32_t block, uint8_t *dst) {
    keepalive();
    Tm tm(0);
    if (s_in_raw) return s_card->readRaw(s_in_bgn + block, dst);
    uint32_t pos = block << 9;
    if (s_in->curPosition() != pos && !s_in->seekSet(pos)) return false;
    return s_in->read(dst, 512) > 0;
}
bool io_tmp_write(uint16_t block, const uint8_t *src) {
    Tm tm(1);
    return s_card->writeBlock(s_tmp_bgn + block, src);
}
bool io_tmp_peek(uint16_t block, uint16_t off, uint8_t n, uint8_t *dst) {
    Tm tm(2);
    return s_card->readPartial(s_tmp_bgn + block, off, n, dst);
}
bool io_out_write(const uint8_t *src, uint16_t n) {
    keepalive();
    Tm tm(4);
    if (s_out_raw) { // src is the whole 512 B buffer; only the last write is shorter
        if (s_out_blk >= s_out_end || !s_card->writeBlockNoWait(s_out_blk, src)) return false;
        ++s_out_blk;
        s_out_bytes += n;
        return true;
    }
    return s_out->write(src, n) == (int16_t)n;
}
bool io_progress(uint32_t) {
    keepalive();
    return true;
}
} // namespace bgcode


// ---- conversion mode: the whole 4 KB window in RAM ------------------------------------------------------
// The printer stops everything but the millisecond timer and the SD card, turns the heaters off and lends the
// converter 10 x 512 B carved out of .bss and the free stack, avoiding what the SD code, the timer and serial
// output still use. Afterwards it restarts, so nothing that was overwritten is used again.
struct Keep { uint16_t a, b; };
static Keep s_keep[28] BG_NOINIT;
static uint8_t s_nkeep BG_NOINIT;
static void keep(const void *p, uint16_t n) {
    if (s_nkeep < 28) s_keep[s_nkeep++] = {(uint16_t)p, (uint16_t)((uint16_t)p + n)};
}
extern "C" {
extern volatile unsigned long timer2_overflow_count;
extern unsigned char timer2_fract;
extern char __data_start, __data_end, __bss_start, __bss_end, __heap_start;
}
// next free n bytes at or after p below hi, or 0
static uint16_t carve(uint16_t &p, uint16_t hi, uint16_t n = 512) {
    for (;;) {
        if ((uint32_t)p + n > hi) return 0;
        bool hit = false;
        for (uint8_t i = 0; i < s_nkeep; ++i)
            if (s_keep[i].a < p + n && s_keep[i].b > p) { p = s_keep[i].b; hit = true; }
        if (!hit) { uint16_t r = p; p += n; return r; }
    }
}
struct BgAccess : public SdBaseFile {
    static void keep_statics() { keep(&cwd_, sizeof(cwd_)); keep(&dateTime_, sizeof(dateTime_)); }
};
// fills ram.in, ram.out and 8 ring slots; false if the RAM is not there
static bool lend_ram(bgcode::Ram &ram) {
    s_nkeep = 0;
    keep(&card, sizeof(card));
    SdVolume::bg_keep(keep);
    BgAccess::keep_statics();
    keep((const void *)&timer2_millis, 4);
    keep((const void *)&timer2_overflow_count, 4);
    keep(&timer2_fract, 1);
    keep(&selectedSerialPort, 1);
    keep(&__heap_start + STACK_GUARD_MARGIN, 4); // stack guard (SdFatUtil)
    keep(stdout, sizeof(FILE));
    keep(&__iob[0], 3 * sizeof(FILE *));
    // 9 x 512 B (input + 8 ring slots) and a text buffer of 512 B, or 256 B from what is left
    uint8_t *got[9];
    uint8_t n = 0;
    uint8_t sp_probe;
    const uint16_t lo1 = (uint16_t)&__bss_start, hi1 = (uint16_t)&__bss_end;
    const uint16_t lo2 = (uint16_t)&__heap_start, hi2 = (uint16_t)&sp_probe - 512; // the converter's own calls
    uint16_t p1 = lo1, p2 = lo2;
    while (n < 9 && (got[n] = (uint8_t *)carve(p1, hi1))) ++n;
    while (n < 9 && (got[n] = (uint8_t *)carve(p2, hi2))) ++n;
    uint16_t osz = 512;
    uint16_t o = carve(p1, hi1);
    if (!o) o = carve(p2, hi2);
    if (!o) {
        osz = 256;
        p1 = lo1;
        p2 = lo2;
        for (uint8_t i = 0; i < n; ++i) keep(got[i], 512);
        o = carve(p1, hi1, 256);
        if (!o) o = carve(p2, hi2, 256);
    }
    printf_P(PSTR("bgcode: ram %u slots + text %u, heap %x sp %x\n"), n, o ? osz : 0, lo2, (uint16_t)&sp_probe);
    if (n < 9) return false;
    ram.in = got[0];
    ram.out = (uint8_t *)o; // may be nullptr: then only with raw output (the SD cache is the text buffer)
    ram.out_size = o ? osz : 0;
    for (uint8_t i = 0; i < 8; ++i) ram.slot[i] = got[1 + i];
    ram.nslots = 8;
    return true;
}
static void enter_conversion_mode() {
    disable_heater();
    cli();
    TIMSK0 = 0; TIMSK1 = 0; TIMSK3 = 0; TIMSK4 = 0; TIMSK5 = 0;
    TIMSK2 = (1 << TOIE2); // _millis() only
    ADCSRA &= ~(1 << ADIE);
    EIMSK = 0;
    PCICR = 0;
    UCSR0B &= ~(1 << RXCIE0);
    UCSR1B &= ~(1 << RXCIE1);
    UCSR2B &= ~(1 << RXCIE2);
    // heaters hard off: hotend soft PWM pin and the bed's timer 0 PWM output
    WRITE(HEATER_0_PIN, LOW);
    TCCR0A &= ~((1 << COM0B1) | (1 << COM0B0));
    WRITE(HEATER_BED_PIN, LOW);
    s_lent = true;
    sei();
}

static const char tmp_name[] PROGMEM = "BGTMP.TMP";
static const uint16_t TMP_BLOCKS = 129; // 64.5 KB: one G-code block (<= 64 KB of text)

// Upper bound of the text a .bgcode gives: a MeatPacked byte becomes at most 4 text bytes (2 characters, each
// with a space put back before it). 0 if the block chain does not add up.
static uint32_t text_bound(BgFile &in) {
    uint8_t h[12];
    if (!in.seekSet(8) || in.read(h, 2) != 2) return 0;
    const uint8_t crc = (h[0] | h[1]) ? 4 : 0;
    uint32_t pos = 10, bound = 0, size = in.fileSize();
    while (pos < size) {
        if (!in.seekSet(pos) || in.read(h, 12) < 8) return 0;
        uint16_t type = h[0] | (uint16_t)h[1] << 8, comp = h[2] | (uint16_t)h[3] << 8;
        uint32_t us, cs;
        memcpy(&us, h + 4, 4);
        memcpy(&cs, h + 8, 4);
        if (!comp) cs = us;
        if (type == 1) bound += us * 4;
        pos += 8 + (comp ? 4 : 0) + (type == 5 ? 6 : 2) + cs + crc;
    }
    return pos == size ? bound : 0;
}

void CardReader::bgcode_convert(const char *name) {
    while (*name == ' ') ++name;
    if (!mounted || sdprinting || isFileOpen() || blocks_queued()) {
        SERIAL_ECHOLNPGM("bgcode: busy");
        return;
    }
    // output name: same 8.3 base, extension GCO
    char oname[13], tname[10];
    uint8_t i = 0;
    while (name[i] && name[i] != '.' && i < 8) { oname[i] = name[i]; ++i; }
    strcpy_P(oname + i, PSTR(".GCO"));
    strcpy_P(tname, tmp_name);

    BgFile in;
    SdBaseFile out, tmp;
    if (!in.open(curDir, name, O_READ)) {
        SERIAL_ECHOLNPGM("bgcode: open failed");
        return;
    }
    tmp.open(curDir, tname, O_WRITE); // stale temp file from an aborted run
    if (tmp.isOpen()) tmp.remove();
    uint32_t end_blk;
    uint8_t step = 1;
    if (tmp.createContiguous(curDir, tname, (uint32_t)TMP_BLOCKS * 512) && ++step && tmp.contiguousRange(&s_tmp_bgn, &end_blk)
        && ++step && out.open(curDir, oname, O_CREAT | O_WRITE | O_TRUNC)) step = 0;
    if (step) {
        printf_P(PSTR("bgcode: create failed %d\n"), step);
        in.close();
        if (tmp.isOpen()) tmp.remove();
        return;
    }
    s_in = &in;
    s_out = &out;
    s_card = &card;
    s_keepalive = _millis();
    s_lent = false;

    s_in_raw = s_out_raw = false;
    bgcode::Ram ram;
    bool full = lend_ram(ram);
    if (full) {
        uint32_t e;
        s_in_raw = in.contiguousRange(&s_in_bgn, &e);
        uint32_t bound = s_in_raw ? text_bound(in) : 0;
        if (bound) {
            out.remove();
            if (out.createContiguous(curDir, oname, bound) && out.contiguousRange(&s_out_blk, &e)) {
                s_out_end = e + 1;
                s_out_bytes = 0;
                s_out_raw = true;
            } else if (!out.isOpen() && !out.open(curDir, oname, O_CREAT | O_WRITE | O_TRUNC)) {
                SERIAL_ECHOLNPGM("bgcode: create failed");
                in.close();
                tmp.remove();
                return;
            }
        }
        printf_P(PSTR("bgcode: raw in %d out %d, bound %lu\n"), s_in_raw, s_out_raw, bound);
        full = s_out_raw || ram.out;
    }
    if (full) {
        SERIAL_ECHOLNPGM("bgcode: conversion mode, heaters off, restart afterwards");
        tmp.remove(); // not needed: no reference reaches past the RAM window
        if (s_out_raw) {
            cache_t *c = volume.cacheClear(); // nothing uses the SD cache until the end: it is the text buffer
            if (!c) s_out_raw = false;
            else {
                ram.out = c->data;
                ram.out_size = 512;
            }
        }
        enter_conversion_mode();
    } else {
        // borrow the idle planner buffer: 512 B input + 2 x 512 B window
        uint8_t *mem = reinterpret_cast<uint8_t *>(block_buffer);
        ram.in = mem;
        ram.slot[0] = mem + 512;
        ram.slot[1] = mem + 1024;
        ram.nslots = 2;
        ram.out = nullptr;
    }
    bgcode::Stats st;
    uint32_t t0 = _millis();
    memset(s_t, 0, sizeof(s_t));
    GPIOR0 = 1;
    bgcode::Result r = bgcode::convert(ram, in.fileSize(), TMP_BLOCKS, &st);
    GPIOR0 = 0;
    uint32_t t1 = _millis();

    in.close();
    if (s_out_raw && r == bgcode::OK && !out.truncate(s_out_bytes)) r = bgcode::ERR_WRITE;
    if (r == bgcode::OK) out.close();
    else out.remove(); // no half-converted G-code on the card
    if (!full) {
        memset(block_buffer, 0, sizeof(block_buffer[0]) * BLOCK_BUFFER_SIZE);
        tmp.remove();
    }
    printf_P(PSTR("bgcode: result %d %s, %lu ms, blocks %lu, in %lu, tmp w %lu, miss %lu, text %lu B\n"), r,
             oname, t1 - t0, st.gcode_blocks, st.in_reads, st.tmp_writes, st.miss_reads, st.out_bytes);
    printf_P(PSTR("bgcode: ms in %lu tmpw %lu miss %lu out %lu\n"), s_t[0], s_t[1], s_t[2], s_t[4]);
    if (full) {
        for (uint32_t t = _millis(); _millis() - t < 20;) wdt_reset(); // let the last line go out
        softReset();
    }
}
#endif // BGCODE
