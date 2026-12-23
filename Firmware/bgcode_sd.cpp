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
#include "cmdqueue.h"
#include "temperature.h"
#include "bgcode.h"
#include <avr/wdt.h>
#include "SdFatUtil.h"
#include "fancheck.h"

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
// converter 9 x 512 B (and a text buffer unless the output is raw) carved out of .bss and the free stack,
// avoiding what the SD code, the timer and serial output still use.
//
// Without a restart afterwards, and without the card where it can: RAM that nothing needs during the
// conversion is lent as it is and needs no copy (idle_spans: the planner's empty block buffer, the command
// queue but the M1100 line itself, the empty serial receive buffer, the free stack). The few bytes between
// those (queue and planner indices, the M1100 line) are copied to a small spill buffer on the stack. Only a
// region with more than that in it is saved to the temp file and read back afterwards; the printer restarts
// only if that fails (card full, pulled or broken).
struct Keep { uint16_t a, b; };
struct Region { uint8_t *p; uint16_t n; };
static Region s_reg[10] BG_NOINIT; // regions saved to the card
static uint8_t s_nreg BG_NOINIT;
static uint32_t s_reg_crc BG_NOINIT;
static uint8_t s_regs[14] BG_NOINIT; // interrupt masks, TCCR0A and OCR0B from before
extern "C" uint32_t bg_crc32(uint32_t c, const uint8_t *p, const uint8_t *end); // bgcode_asm.cpp
static uint32_t regions_crc() {
    uint32_t c = 0xFFFFFFFF;
    for (uint8_t i = 0; i < s_nreg; ++i) c = bg_crc32(c, s_reg[i].p, s_reg[i].p + s_reg[i].n);
    return c;
}
// records of {address (2 B), length (1 B), bytes}
struct Spill {
    static const uint8_t SIZE = 80;
    uint8_t n;
    uint8_t d[SIZE];
};
static Keep s_idle[5] BG_NOINIT;
static uint8_t s_nidle BG_NOINIT;
static void idle(const void *a, const void *b) {
    if (s_nidle < 5 && a < b) s_idle[s_nidle++] = {(uint16_t)a, (uint16_t)b};
}
static bool is_idle(uint16_t p) {
    for (uint8_t i = 0; i < s_nidle; ++i)
        if (p >= s_idle[i].a && p < s_idle[i].b) return true;
    return false;
}
// copies the bytes of [r, r + n) that are not idle to the spill buffer; false (and nothing kept) if they do
// not fit
static bool spill_take(Spill &sp, uint16_t r, uint16_t n) {
    uint8_t k = sp.n;
    for (uint16_t p = r; p < r + n;) {
        if (is_idle(p)) { ++p; continue; }
        uint16_t q = p;
        while (q < r + n && !is_idle(q) && q - p < 255) ++q;
        uint8_t len = q - p;
        if (k + 3 + len > Spill::SIZE) return false;
        sp.d[k] = (uint8_t)p; sp.d[k + 1] = p >> 8; sp.d[k + 2] = len;
        memcpy(sp.d + k + 3, (const void *)p, len);
        k += 3 + len;
        p = q;
    }
    sp.n = k;
    return true;
}
static void spill_restore(const Spill &sp) {
    for (uint8_t k = 0; k < sp.n; k += 3 + sp.d[k + 2])
        memcpy((void *)(sp.d[k] | (uint16_t)sp.d[k + 1] << 8), sp.d + k + 3, sp.d[k + 2]);
}
static Keep s_keep[32] BG_NOINIT;
static uint8_t s_nkeep BG_NOINIT;
static void keep(const void *p, uint16_t n) {
    if (s_nkeep < 32) s_keep[s_nkeep++] = {(uint16_t)p, (uint16_t)((uint16_t)p + n)};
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
static bool lend_ram(bgcode::Ram &ram, Spill &sp) {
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
    uint8_t sp_probe;
    const uint16_t lo1 = (uint16_t)&__bss_start, hi1 = (uint16_t)&__bss_end;
    const uint16_t lo2 = (uint16_t)&__heap_start, hi2 = (uint16_t)&sp_probe - 512; // the converter's own calls
    // what nothing reads before it is written again (the caller checked that the planner is empty)
    s_nidle = 0;
    idle(block_buffer, block_buffer + BLOCK_BUFFER_SIZE);
    if (rx_buffer.head == rx_buffer.tail) idle(rx_buffer.buffer, rx_buffer.buffer + RX_BUFFER_SIZE);
    if (buflen == 1 && serial_count == 0) { // only M1100 queued: keep its line, the rest is free
        const char *f = cmdbuffer + bufindr;
        idle(cmdbuffer, f);
        idle(f + CMDHDRSIZE + strlen(f + CMDHDRSIZE) + 1, cmdbuffer + sizeof(cmdbuffer));
    }
    idle((const void *)lo2, (const void *)hi2);
    sp.n = 0;
    uint8_t *got[9];
    uint8_t n = 0, nsave = 0;
    uint16_t save = 0; // bit i: got[i] holds RAM still in use, so it is saved to the card
    // .bss first: a region whose bytes in use fit the spill buffer is lent as it is, any other one is saved
    uint16_t p = lo1;
    while (n < 9 && (got[n] = (uint8_t *)carve(p, hi1))) {
        if (!spill_take(sp, (uint16_t)got[n], 512)) save |= 1 << n, ++nsave;
        ++n;
    }
    p = lo2; // then the free stack
    while (n < 9 && (got[n] = (uint8_t *)carve(p, hi2))) ++n;
    for (uint8_t i = 0; i < n; ++i) keep(got[i], 512);
    uint16_t osz = 512, o = 0;
    for (; !o && osz >= 256; osz >>= 1) { // a text buffer from what is left (only needed without raw output)
        p = lo2;
        if (!(o = carve(p, hi2, osz))) o = carve(p = lo1, hi1, osz);
    }
    if (o) osz <<= 1;
    printf_P(PSTR("bgcode: ram %u slots (%u saved, spill %u) + text %u, heap %x sp %x\n"), n, nsave, sp.n,
             o ? osz : 0, lo2, (uint16_t)&sp_probe);
    if (n < 9) return false;
    ram.in = got[0];
    ram.out = (uint8_t *)o; // may be nullptr: then only with raw output (the SD cache is the text buffer)
    ram.out_size = o ? osz : 0;
    s_nreg = 0;
    for (uint8_t i = 0; i < 9; ++i)
        if (save & (1 << i)) s_reg[s_nreg++] = {got[i], 512};
    for (uint8_t i = 0; i < 8; ++i) ram.slot[i] = got[1 + i];
    ram.nslots = 8;
    return true;
}
static void enter_conversion_mode() {
    disable_heater();
    // let the heater PWMs settle at 0 (the bed's timer 0 state machine runs at about 30 Hz)
    for (uint32_t t = _millis(); _millis() - t < 100;) manage_heater();
    cli();
    s_regs[0] = TIMSK0; s_regs[1] = TIMSK1; s_regs[2] = TIMSK2; s_regs[3] = TIMSK3; s_regs[4] = TIMSK4;
    s_regs[5] = TIMSK5; s_regs[6] = ADCSRA; s_regs[7] = EIMSK; s_regs[8] = PCICR; s_regs[9] = UCSR0B;
    s_regs[10] = UCSR1B; s_regs[11] = TCCR0A; s_regs[12] = UCSR2B; s_regs[13] = OCR0B;
    TIMSK0 = 0; TIMSK1 = 0; TIMSK3 = 0; TIMSK4 = 0; TIMSK5 = 0;
    TIMSK2 = (1 << TOIE2); // _millis() only
    ADCSRA &= ~(1 << ADIE);
    EIMSK = 0;
    PCICR = 0;
    UCSR0B &= ~(1 << RXCIE0);
    UCSR1B &= ~(1 << RXCIE1);
    UCSR2B &= ~(1 << RXCIE2);
    // heaters hard off: the hotend's soft PWM pin, and the bed's timer 0 PWM held in the state its own
    // automaton uses for off (inverting fast PWM at full compare: output constant low)
    WRITE(HEATER_0_PIN, LOW);
    OCR0B = 255;
    TCCR0A |= (1 << COM0B1) | (1 << COM0B0);
    WRITE(HEATER_BED_PIN, LOW);
    s_lent = true;
    sei();
}
// back to normal: lent RAM restored, interrupts as before; temperature model and fan check start afresh
// because they missed the pause. Heaters stay off (targets 0 since enter_conversion_mode()).
static void leave_conversion_mode() {
    cli();
    OCR0B = s_regs[13];
    TCCR0A = s_regs[11];
    UCSR2B = s_regs[12];
    UCSR1B = s_regs[10]; UCSR0B = s_regs[9]; PCICR = s_regs[8]; EIMSK = s_regs[7];
    ADCSRA = (ADCSRA & ~(1 << ADIE)) | (s_regs[6] & (1 << ADIE));
    TIMSK5 = s_regs[5]; TIMSK4 = s_regs[4]; TIMSK3 = s_regs[3]; TIMSK2 = s_regs[2]; TIMSK1 = s_regs[1];
    TIMSK0 = s_regs[0];
    s_lent = false;
    sei();
    thermal_model_set_enabled(thermal_model_enabled()); // re-initialises the model from the current temperatures
    resetFanCheck();
    manage_heater();
}
static bool save_ram() {
    s_reg_crc = regions_crc();
    for (uint8_t i = 0; i < s_nreg; ++i)
        if (!s_card->writeBlock(s_tmp_bgn + i, s_reg[i].p)) return false;
    return true;
}
static bool restore_ram() {
    for (uint8_t i = 0; i < s_nreg; ++i) {
        uint8_t *p = s_reg[i].p;
        uint16_t n = s_reg[i].n;
        if (n == 512 ? !s_card->readRaw(s_tmp_bgn + i, p)
                     : !s_card->readPartial(s_tmp_bgn + i, 0, 255, p) ||
                       !s_card->readPartial(s_tmp_bgn + i, 255, (uint8_t)(n - 255), p + 255))
            return false;
    }
    return regions_crc() == s_reg_crc;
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
    Spill spill;
    bool full = lend_ram(ram, spill);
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
        if (full && !s_out_raw && ram.out < (uint8_t *)&__bss_end) // a text buffer carved from .bss is saved too
            s_reg[s_nreg++] = {ram.out, ram.out_size};
    }
    bool restart = false;
    if (full) {
        SERIAL_ECHOLNPGM("bgcode: conversion mode, heaters off");
        if (s_out_raw) {
            cache_t *c = volume.cacheClear(); // nothing uses the SD cache until the end: it is the text buffer
            if (!c) s_out_raw = false;
            else {
                ram.out = c->data;
                ram.out_size = 512;
            }
        }
        enter_conversion_mode();
        // the temp file is not needed for back-references now: it keeps the lent RAM instead
        restart = s_nreg && !save_ram();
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
    if (full) {
        if (!restart) restart = !restore_ram();
        if (!restart) {
            spill_restore(spill);
            leave_conversion_mode();
        }
    } else memset(block_buffer, 0, sizeof(block_buffer[0]) * BLOCK_BUFFER_SIZE);
    if (!restart) tmp.remove();
    printf_P(PSTR("bgcode: result %d %s, %lu ms, blocks %lu, in %lu, tmp w %lu, miss %lu, text %lu B\n"), r,
             oname, t1 - t0, st.gcode_blocks, st.in_reads, st.tmp_writes, st.miss_reads, st.out_bytes);
    printf_P(PSTR("bgcode: ms in %lu tmpw %lu miss %lu out %lu\n"), s_t[0], s_t[1], s_t[2], s_t[4]);
    if (restart) {
        SERIAL_ECHOLNPGM("bgcode: could not restore the RAM, restarting");
        for (uint32_t t = _millis(); _millis() - t < 20;) wdt_reset(); // let the last line go out
        softReset();
    }
}
#endif // BGCODE
