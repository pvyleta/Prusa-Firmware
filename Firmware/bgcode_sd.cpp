// SD card glue for the binary G-code converter (bgcode.cpp), build option BGCODE.
//
// M1100 <8.3 name>: converts NAME.BGC in the current folder to NAME.GCO next to it; the SD menu sends M1100 P.
// Only while the printer is idle. Conversion mode: heaters and all interrupts but the millisecond timer off, and
// the full 4 KB window plus a 512 B input buffer in one block of lent RAM below the stack: buffers tagged BG_LEND
// (bglend.h) and free stack. What is in use there is spilled to the stack, rebuilt, or saved to the contiguous
// temp file BGTMP.TMP and read back. The output is written as BGOUT.TMP and renamed when it is complete.
// (BG_GENERIC, off on the AVR: any format, with a 1 KB window and each decoded block in BGTMP.TMP.)
#include "Marlin.h"
#ifdef BGCODE
#include "cardreader.h"
#include "planner.h"
#include "stepper.h"
#include "cmdqueue.h"
#include "temperature.h"
#include "bgcode.h"
#include <avr/wdt.h>
#include "SdFatUtil.h"
#include "fancheck.h"
#include "mesh_bed_leveling.h"
#include "ConfigurationStore.h"
#include "bglend.h"
#include "ultralcd.h"

// SdBaseFile::read() is protected (SdFile reads through its G-code filter); the converter needs raw reads.
struct BgFile : public SdBaseFile {
    using SdBaseFile::read;
    // new 8.3 name in the same folder: only the directory entry's name changes (SdBaseFile::rename() makes a
    // new entry and costs 1 KB of flash)
    bool rename83(const char *name) {
        uint8_t n[11];
        const char *p;
        if (!make83Name(name, n, &p) || !sync()) return false;
        dir_t *d = cacheDirEntry(1); // SdVolume::CACHE_FOR_WRITE (private there)
        if (!d) return false;
        memcpy(d->name, n, 11);
        return sync();
    }
};

#define BG_NOINIT
static BgFile *s_in BG_NOINIT;
static SdBaseFile *s_out BG_NOINIT;
static Sd2Card *s_card BG_NOINIT;
static uint32_t s_tmp_bgn BG_NOINIT;          // first raw block of the temp file
static uint32_t s_keepalive BG_NOINIT;
static bool s_lent BG_NOINIT;
static bool s_menu;               // M1100 P: percentage on the display
static uint8_t s_pct;
static uint32_t s_in_size;                 // conversion mode: interrupts and heaters off, RAM lent out
// conversion mode with contiguous files: raw block reads (no CRC16, the converter checks CRC32) and raw block
// writes that return while the card still programs the block
static bool s_in_raw BG_NOINIT, s_out_raw BG_NOINIT;
static uint32_t s_in_bgn BG_NOINIT, s_out_blk BG_NOINIT, s_out_end BG_NOINIT, s_out_bytes BG_NOINIT;
#ifndef BG_DIAG
#define BG_DIAG 0 // 1: timing and RAM details over serial (prototype/bgcode, printer timing test)
#endif
#if BG_DIAG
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
#else
struct Tm { Tm(uint8_t) {} };
#endif

static uint16_t s_hi; // top of the lent block: the converter's stack must stay above it
static bool s_stack_bad;
#ifndef BG_STACK_GAP
#define BG_STACK_GAP 256 // the converter's stack below lend_ram(): about 190 B in MK404, see 'stack spare'
#endif
enum { STACK_GUARD = 16, GUARD_BYTE = 0xA5 };
// conversion mode: the lent block lies right below the converter's stack. The STACK_GUARD bytes above it are
// painted; if the stack ever reaches them, the conversion stops (and the lent RAM is restored as usual).
static bool __attribute__((noinline)) stack_ok() {
    if (SP < s_hi + STACK_GUARD) s_stack_bad = true;
    for (uint8_t i = 0; i < STACK_GUARD; ++i)
        if (((volatile uint8_t *)s_hi)[i] != GUARD_BYTE) s_stack_bad = true;
    return !s_stack_bad;
}
static bool __attribute__((noinline)) keepalive() {
    if (s_lent) {
        wdt_reset(); // nothing else runs in conversion mode
        return stack_ok();
    }
    if (_millis() - s_keepalive >= 100) {
        s_keepalive = _millis();
        uint8_t tag = GPIOR0;
        GPIOR0 = 7;
        manage_heater(); // also resets the watchdog
        GPIOR0 = tag;
    }
    return true;
}

extern "C" uint32_t bg_crc32(uint32_t c, const uint8_t *p, const uint8_t *end); // bgcode_asm.cpp
namespace bgcode {
bool io_in_read_crc(uint32_t block, uint8_t *dst, uint32_t *crc) {
    if (!s_in_raw) {
        if (!io_in_read(block, dst)) return false;
        *crc = bg_crc32(*crc, dst, dst + 512);
        return true;
    }
    if (!keepalive()) return false;
    Tm tm(0);
    return s_card->readRawCrc(s_in_bgn + block, dst, crc);
}
bool io_in_read(uint32_t block, uint8_t *dst) {
    if (!keepalive()) return false;
    Tm tm(0);
    if (s_in_raw) return s_card->readRaw(s_in_bgn + block, dst);
    uint32_t pos = block << 9;
    if (s_in->curPosition() != pos && !s_in->seekSet(pos)) return false;
    return s_in->read(dst, 512) > 0;
}
#if BG_GENERIC
bool io_tmp_write(uint16_t block, const uint8_t *src) {
    Tm tm(1);
    return s_card->writeBlock(s_tmp_bgn + block, src);
}
bool io_tmp_peek(uint16_t block, uint16_t off, uint8_t n, uint8_t *dst) {
    Tm tm(2);
    return s_card->readPartial(s_tmp_bgn + block, off, n, dst);
}
#endif
bool io_out_write(const uint8_t *src, uint16_t n) {
    if (!keepalive()) return false;
    Tm tm(4);
    if (s_out_raw) { // src is the whole 512 B buffer; only the last write is shorter
        if (s_out_blk >= s_out_end || !s_card->writeBlockNoWait(s_out_blk, src)) return false;
        ++s_out_blk;
        s_out_bytes += n;
        return true;
    }
    return s_out->write(src, n) == (int16_t)n;
}
bool io_progress(uint32_t pos) {
    if (s_menu) {
        const uint8_t pct = (uint8_t)((pos >> 8) * 100 / ((s_in_size >> 8) + 1));
        if (pct != s_pct) lcd_bgcode_progress(s_pct = pct);
    }
    return keepalive();
}
} // namespace bgcode


// ---- conversion mode: the whole 4 KB window in RAM ------------------------------------------------------
// The printer stops everything but the millisecond timer and the SD card, turns the heaters off and lends the
// Conversion mode lends the converter one contiguous block of 9 x 512 B (input + the 4 KB window, and 256 B
// for text unless the output is raw), right below the stack the converter itself needs. It starts in .noinit,
// where the buffers tagged BG_LEND (bglend.h) lie, and goes on into the free stack. Nothing restarts afterwards:
// - idle as it is: the empty planner block buffer, the command queue but the M1100 line, the empty serial
//   receive buffer, the free stack;
// - rebuilt afterwards: the settings (cs) and the thermal model from EEPROM when they still match it, the bed
//   mesh (marked invalid: every print probes again);
// - the few bytes in use in between (M1100's line, queue indices, rx head and tail, the stack guard) go to a
//   small spill buffer on the stack;
// - what is left (a setting changed but not saved, a fuller queue, .bss below .noinit) is saved to the temp
//   file and read back with a CRC check. Only if that fails does the printer restart.
extern "C" char __heap_start, __noinit_start, __noinit_end;
// zeroes the BG_LEND buffers at start-up, before the constructors, as .bss would be
__attribute__((naked, used, section(".init3"))) static void bg_lend_zero() {
    for (char *p = &__noinit_start; p < &__noinit_end; ++p) *p = 0;
}
struct Range { uint16_t a, b; };
struct Region { uint8_t *p; uint16_t n; };
static Region s_reg[12]; // regions saved to the card, at most 512 B each
static uint8_t s_nreg;
static uint32_t s_reg_crc;
static uint8_t s_regs[14]; // interrupt masks, TCCR0A and OCR0B from before
static uint8_t s_rebuild;  // REB_* to rebuild afterwards
enum { REB_CS = 1, REB_TM = 2, REB_MBL = 4 };
extern "C" uint32_t bg_crc32(uint32_t c, const uint8_t *p, const uint8_t *end); // bgcode_asm.cpp
static uint32_t regions_crc() {
    uint32_t c = 0xFFFFFFFF;
    for (uint8_t i = 0; i < s_nreg; ++i) c = bg_crc32(c, s_reg[i].p, s_reg[i].p + s_reg[i].n);
    return c;
}
// on the stack of bgcode_convert(): what lend_ram() found, until the RAM is back
struct Spill {
    static const uint8_t SIZE = 112, NIDLE = 18, NZERO = 4;
    uint8_t n, nidle, nzero;
    uint8_t d[SIZE];    // spilled bytes: records of {address (2 B), length (1 B), bytes}
    Range idle[NIDLE];  // idle, rebuilt or saved: not spilled
    Range zero[NZERO];  // zeroed afterwards
};
static Spill *s_sp;
static bool s_ok;
static void idle(const void *a, const void *b) {
    if (a >= b) return;
    if (s_sp->nidle < Spill::NIDLE) s_sp->idle[s_sp->nidle++] = {(uint16_t)a, (uint16_t)b};
    else s_ok = false;
}
static bool is_idle(const Spill &sp, uint16_t p) {
    for (uint8_t i = 0; i < sp.nidle; ++i)
        if (p >= sp.idle[i].a && p < sp.idle[i].b) return true;
    return false;
}
// a buffer from another module (bglend.h)
static void lend(const void *p, unsigned n, unsigned char kind) {
    const uint8_t *q = (const uint8_t *)p;
    if (kind == BG_ZERO) {
        bool z = true;
        for (unsigned i = 0; i < n && z; ++i) z = !q[i];
        if (z && s_sp->nzero < Spill::NZERO) s_sp->zero[s_sp->nzero++] = {(uint16_t)p, (uint16_t)(q + n)};
        else kind = BG_SAVE;
    }
    if (kind != BG_SAVE) idle(p, q + n); // saved: lend_ram() saves what is not idle
}
// adds a record of [p, p + len) to the spill buffer; false if it does not fit
static bool spill_add(Spill &sp, uint16_t p, uint8_t len) {
    if (sp.n + 3 + len > Spill::SIZE) return false;
    uint8_t *d = sp.d + sp.n;
    d[0] = (uint8_t)p; d[1] = p >> 8; d[2] = len;
    memcpy(d + 3, (const void *)p, len);
    sp.n += 3 + len;
    return true;
}
// the runs of [r, e) that are not idle: short ones spilled, longer ones (or all, without room) saved to the card
static bool keep_runs(Spill &sp, uint16_t r, uint16_t e, bool may_save) {
    for (uint16_t p = r; p < e;) {
        if (is_idle(sp, p)) { ++p; continue; }
        uint16_t q = p;
        while (q < e && q - p < 512 && !is_idle(sp, q)) ++q;
        if (!(q - p <= 32 && spill_add(sp, p, q - p))) {
            if (!may_save || s_nreg >= 12) return false;
            s_reg[s_nreg++] = {(uint8_t *)p, (uint16_t)(q - p)};
        }
        p = q;
    }
    return true;
}
static void spill_restore(const Spill &sp) {
    for (uint8_t k = 0; k < sp.n; k += 3 + sp.d[k + 2])
        memcpy((void *)(sp.d[k] | (uint16_t)sp.d[k + 1] << 8), sp.d + k + 3, sp.d[k + 2]);
    for (uint8_t i = 0; i < sp.nzero; ++i) memset((void *)sp.zero[i].a, 0, sp.zero[i].b - sp.zero[i].a);
}
static bool overlaps(uint16_t a, uint16_t b, const void *p, uint16_t n) {
    return (uint16_t)p < b && (uint16_t)p + n > a;
}
static bool cs_matches_eeprom() {
    const uint8_t *r = (const uint8_t *)&cs;
    for (uint16_t i = 0; i < sizeof(cs); ++i)
        if (eeprom_read_byte((uint8_t *)EEPROM_M500_base + i) != r[i]) return false;
    return true;
}
// fills ram.in, ram.out and 8 ring slots; false if the RAM is not there
#ifdef FTS_EXCITE
void m957_bg_lend(bg_lend_fn f); // Marlin_main.cpp
#endif
static __attribute__((noinline)) bool lend_ram(bgcode::Ram &ram, Spill &sp, bool text) {
    const uint16_t need = 9 * 512 + (text ? 256 : 0);
    const uint16_t hi = SP - BG_STACK_GAP; // less what the converter's own calls take: about 180 B in MK404 ('stack spare')
    const uint16_t lo = hi - need;
    s_hi = hi;
    s_nreg = s_rebuild = 0;
    sp.n = sp.nidle = sp.nzero = 0;
    s_sp = &sp;
    s_ok = true;
    if (lo < (uint16_t)&__noinit_start) { // only .noinit and the free stack are lent
        printf_P(PSTR("bgcode: ram short by %u B\n"), (uint16_t)&__noinit_start - lo);
        return false;
    }
    // idle as they are (the caller checked that the planner is empty)
    idle(block_buffer, block_buffer + BLOCK_BUFFER_SIZE);
    if (buflen == 1 && serial_count == 0) { // only M1100 queued: its line is spilled, the rest is free
        const char *f = cmdbuffer + bufindr;
        idle(cmdbuffer, f);
        idle(f + CMDHDRSIZE + strlen(f + CMDHDRSIZE) + 1, cmdbuffer + sizeof(cmdbuffer));
    }
    if (rx_buffer.head == rx_buffer.tail) idle(rx_buffer.buffer, rx_buffer.buffer + RX_BUFFER_SIZE);
    // rebuilt afterwards, or saved
    if (overlaps(lo, hi, &cs, sizeof(cs))) {
        if (cs_matches_eeprom()) s_rebuild |= REB_CS, idle(&cs, &cs + 1);
    }
    if (overlaps(lo, hi, thermal_model_bg_data(), thermal_model_bg_size())) {
        if (thermal_model_bg_matches_eeprom()) {
            s_rebuild |= REB_TM;
            idle(thermal_model_bg_data(), (const uint8_t *)thermal_model_bg_data() + thermal_model_bg_size());
        }
    }
    if (overlaps(lo, hi, &mbl, sizeof(mbl))) s_rebuild |= REB_MBL, idle(&mbl, &mbl + 1);
    lang_bg_lend(lend);
#ifdef FTS_STEPPER
    st_bg_lend(lend);
#endif
#ifdef FTS_EXCITE
    m957_bg_lend(lend);
#endif
    // the free stack, but the stack guard (SdFatUtil), which is spilled
    const uint16_t guard = (uint16_t)(&__heap_start + STACK_GUARD_MARGIN);
    idle(&__heap_start, (const void *)guard);
    idle((const void *)(guard + 4), (const void *)hi);
    // the rest: tagged state with no rule of its own is saved (short runs spilled), the stack guard spilled
    const bool ok = s_ok && keep_runs(sp, lo, (uint16_t)&__noinit_end, true) &&
                    keep_runs(sp, (uint16_t)&__noinit_end, hi, false);
    uint16_t saved = 0;
    for (uint8_t i = 0; i < s_nreg; ++i) saved += s_reg[i].n;
#if BG_DIAG
    printf_P(PSTR("bgcode: ram %x-%x, noinit %x-%x, saved %u B in %u, spill %u, rebuild %u\n"), lo, hi,
             (uint16_t)&__noinit_start, (uint16_t)&__noinit_end, saved, s_nreg, sp.n, s_rebuild);
#else
    (void)saved;
#endif
    if (!ok) return false;
    uint8_t *m = (uint8_t *)lo;
    ram.in = m;
    for (uint8_t i = 0; i < 8; ++i) ram.slot[i] = m + 512 * (1 + i);
    ram.nslots = 8;
    ram.out = text ? m + 9 * 512 : nullptr; // without: raw output, the SD cache is the text buffer
    ram.out_size = text ? 256 : 0;
    return true;
}
// after the RAM came back
static void rebuild() {
    if (s_rebuild & REB_CS) eeprom_read_block(&cs, (const void *)EEPROM_M500_base, sizeof(cs));
    if (s_rebuild & REB_TM) thermal_model_bg_reload();
    if (s_rebuild & REB_MBL) mbl.reset();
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
        if (n == 512) {
            if (!s_card->readRaw(s_tmp_bgn + i, p)) return false;
        } else
            for (uint16_t o = 0; o < n; o += 255)
                if (!s_card->readPartial(s_tmp_bgn + i, o, (uint8_t)(n - o < 255 ? n - o : 255), p + o)) return false;
    }
    return regions_crc() == s_reg_crc;
}

static const char tmp_name[] PROGMEM = "BGTMP.TMP";
#if BG_GENERIC
static const uint16_t TMP_BLOCKS = 129; // 64.5 KB: one G-code block (<= 64 KB of text)
#else
static const uint16_t TMP_BLOCKS = sizeof(s_reg) / sizeof(s_reg[0]); // only the saved RAM regions
#endif

// Upper bound of the text a .bgcode gives: a MeatPacked byte becomes at most 4 text bytes (2 characters, each
// with a space put back before it). 0 if the block chain does not add up.
static uint32_t text_bound(BgFile &in) {
    uint8_t h[12];
    if (!in.seekSet(8) || in.read(h, 2) != 2) return 0;
    const uint8_t crc = (h[0] | h[1]) ? 4 : 0;
    uint32_t pos = 10, bound = 0, size = in.fileSize();
    while (pos < size) {
        if (!keepalive() || !in.seekSet(pos) || in.read(h, 12) < 8) return 0;
        uint16_t type = h[0] | (uint16_t)h[1] << 8, comp = h[2] | (uint16_t)h[3] << 8;
        uint32_t us, cs;
        memcpy(&us, h + 4, 4);
        memcpy(&cs, h + 8, 4);
        if (!comp) cs = us;
        if (type == 1) bound += us * 4;
        const uint8_t head = 8 + (comp ? 4 : 0) + (type == 5 ? 6 : 2) + crc;
        if (size - pos < head || size - pos - head < cs) return 0; // (a sum could wrap around)
        pos += head + cs;
    }
    return pos == size ? bound : 0;
}

void bgcode_out_name(const char *name, char *gco) {
    uint8_t i = 0;
    while (name[i] && name[i] != '.' && i < 8) { gco[i] = name[i]; ++i; }
    strcpy_P(gco + i, PSTR(".GCO"));
}
static const char out_name[] PROGMEM = "BGOUT.TMP"; // the G-code until it is complete
static void remove_stale(SdBaseFile *dir, const char *pname) {
    char n[10];
    strcpy_P(n, pname);
    SdBaseFile f;
    if (f.open(dir, n, O_WRITE)) f.remove(); // left by a power cut or a pulled card
}
uint32_t CardReader::bgcode_size(const char *name) {
    SdBaseFile f;
    if (!f.open(curDir, name, O_READ)) return 0;
    const uint32_t n = f.fileSize();
    f.close();
    return n;
}
uint8_t CardReader::bgcode_convert(const char *name, bool menu, char *gco) {
    while (*name == ' ') ++name;
    st_synchronize(); // the planner and the shaper's delay lines empty
    char oname[13], tname[10], wname[10];
    bgcode_out_name(name, oname);
    if (gco) strcpy(gco, oname);
    // heaters go off and stay off: not under a print, and not under a host that has just set a temperature. From
    // the menu a preheated printer is fine, the G-code printed next heats up again
    if (!mounted || printJobOngoing() || printingIsPaused() || isFileOpen() || blocks_queued()
        || (!menu && (target_temperature[0] || target_temperature_bed))) {
        SERIAL_ECHOLNPGM("bgcode: busy");
        return bgcode::ERR_BUSY;
    }
    strcpy_P(tname, tmp_name);
    strcpy_P(wname, out_name);

    BgFile in, out;
    SdBaseFile tmp;
    if (!in.open(curDir, name, O_READ)) {
        SERIAL_ECHOLNPGM("bgcode: open failed");
        return bgcode::ERR_OPEN;
    }
    remove_stale(curDir, tmp_name);
    remove_stale(curDir, out_name);
    uint32_t end_blk;
    uint8_t step = 1;
    if (tmp.createContiguous(curDir, tname, (uint32_t)TMP_BLOCKS * 512) && ++step && tmp.contiguousRange(&s_tmp_bgn, &end_blk)
        && ++step && out.open(curDir, wname, O_CREAT | O_WRITE | O_TRUNC)) step = 0;
    if (step) {
        printf_P(PSTR("bgcode: create failed %d\n"), step);
        in.close();
        if (tmp.isOpen()) tmp.remove();
        return bgcode::ERR_SPACE;
    }
    s_in = &in;
    s_out = &out;
    s_card = &card;
    s_keepalive = _millis();
    s_lent = false;

    s_in_raw = s_out_raw = false;
    bgcode::Ram ram;
    Spill spill;
    // contiguous files: raw block I/O, and the SD cache is the text buffer
    uint32_t e;
    s_in_raw = in.contiguousRange(&s_in_bgn, &e);
    uint32_t bound = s_in_raw ? text_bound(in) : 0;
    if (bound) {
        out.remove();
        if (out.createContiguous(curDir, wname, bound) && out.contiguousRange(&s_out_blk, &e)) {
            s_out_end = e + 1;
            s_out_bytes = 0;
            s_out_raw = true;
        } else if (!out.isOpen() && !out.open(curDir, wname, O_CREAT | O_WRITE | O_TRUNC)) {
            SERIAL_ECHOLNPGM("bgcode: create failed");
            in.close();
            tmp.remove();
            return bgcode::ERR_SPACE;
        }
    }
#if BG_DIAG
    printf_P(PSTR("bgcode: raw in %d out %d, bound %lu\n"), s_in_raw, s_out_raw, bound);
#endif
    bool full = lend_ram(ram, spill, !s_out_raw);
    if (!full) { // the slow path, with the temp file and buffered writes
        const bool no_room = bound && !s_out_raw; // without raw output the text buffer needs 256 B more
        if (s_out_raw) out.truncate(0);
        s_in_raw = s_out_raw = false;
#if !BG_GENERIC
        in.close();
        out.remove();
        tmp.remove();
        const uint8_t r = no_room ? bgcode::ERR_SPACE : bgcode::ERR_RAM; // no contiguous room on the card
        printf_P(PSTR("bgcode: result %d %s\n"), r, oname);
        return r;
#endif
    }
    bool restart = false, saved = true;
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
        saved = save_ram();
    }
#if BG_GENERIC
    else {
        // borrow the idle planner buffer: 512 B input + 2 x 512 B window
        uint8_t *mem = reinterpret_cast<uint8_t *>(block_buffer);
        ram.in = mem;
        ram.slot[0] = mem + 512;
        ram.slot[1] = mem + 1024;
        ram.nslots = 2;
        ram.out = nullptr;
    }
#endif
    bgcode::Stats st;
    s_menu = menu;
    s_pct = 0xFF;
    s_in_size = in.fileSize();
    uint16_t paint = 0; // the stack guard, and how deep the converter's stack goes, painted from the lent block up
    s_stack_bad = false;
    if (full) {
        paint = BG_DIAG ? SP - 16 : s_hi + STACK_GUARD; // below the stack pointer, nothing lives
        for (uint8_t *p = (uint8_t *)s_hi; p < (uint8_t *)paint; ++p) *p = GUARD_BYTE;
    }
    uint32_t t0 = _millis();
#if BG_DIAG
    memset(s_t, 0, sizeof(s_t));
    GPIOR0 = 1;
#endif
    // the RAM could not be saved: nothing in it has been touched yet, so just stop
    bgcode::Result r = saved ? bgcode::convert(ram, in.fileSize(), TMP_BLOCKS, &st) : bgcode::ERR_WRITE;
#if BG_DIAG
    GPIOR0 = 0;
#endif
    uint32_t t1 = _millis();
    if (full && !stack_ok()) r = bgcode::ERR_STACK; // the window may be damaged: the output is not trusted

    s_menu = false;
    in.close();
    if (s_out_raw && !s_card->writeStatus() && r == bgcode::OK) r = bgcode::ERR_WRITE; // blocks went out unconfirmed
    if (s_out_raw && r == bgcode::OK && !out.truncate(s_out_bytes)) r = bgcode::ERR_WRITE;
    // the G-code gets its name only when it is complete and every G-code block's checksum passed
    if (r == bgcode::OK) {
        SdBaseFile old;
        if (old.open(curDir, oname, O_READ)) { // an old one, which may be read-only
            old.close();
            if (!old.open(curDir, oname, O_WRITE) || !old.remove()) r = bgcode::ERR_WRITE;
        }
        if (r == bgcode::OK && (!out.rename83(oname) || !out.close())) r = bgcode::ERR_WRITE;
    }
    if (r != bgcode::OK) out.remove(); // no half-converted G-code on the card
    if (full) {
        if (saved) restart = !restore_ram();
        if (!restart) {
            spill_restore(spill);
            rebuild();
            leave_conversion_mode();
        }
    }
#if BG_GENERIC
    else memset(block_buffer, 0, sizeof(block_buffer[0]) * BLOCK_BUFFER_SIZE);
#endif
    if (!restart) tmp.remove();
    // the G-code replaces the .bgcode, unless the file came without checksums to prove the conversion
    if (r == bgcode::OK && menu && st.checked && (!in.open(curDir, name, O_WRITE) || !in.remove()))
        SERIAL_ECHOLNPGM("bgcode: could not remove the .bgcode");
#if BG_DIAG
    printf_P(PSTR("bgcode: result %d %s, %lu ms, blocks %lu, in %lu, tmp w %lu, miss %lu, text %lu B\n"), r,
             oname, t1 - t0, st.gcode_blocks, st.in_reads, st.tmp_writes, st.miss_reads, st.out_bytes);
    printf_P(PSTR("bgcode: ms in %lu tmpw %lu miss %lu out %lu\n"), s_t[0], s_t[1], s_t[2], s_t[4]);
#else
    printf_P(PSTR("bgcode: result %d %s, %lu ms\n"), r, oname, t1 - t0);
#endif
    if (BG_DIAG && paint) {
        uint16_t p = s_hi;
        while (p < paint && *(uint8_t *)p == GUARD_BYTE) ++p;
        printf_P(PSTR("bgcode: stack spare %u B above the lent block\n"), p - s_hi);
    }
    if (restart) {
        SERIAL_ECHOLNPGM("bgcode: could not restore the RAM, restarting");
        for (uint32_t t = _millis(); _millis() - t < 20;) wdt_reset(); // let the last line go out
        softReset();
    }
    return r;
}

#ifdef BG_UPLOAD
// ---- test builds only: a binary file over USB (the printer's USB chip loses ';', so M28 can't carry it) ----
// M1101 O<size> NAME  create NAME (8.3, must not exist) contiguous, <size> bytes
// M1101 D<base64>     80 characters = 59 data bytes + CRC-8 over them and the file offset's low byte; the last
//                     line may be shorter. A bad line answers "M1101 resend <offset>" and the rest is ignored
// M1101 R<offset>     go on from there
// M1101 C             close; answers "M1101 done <size> <crc32>" (CRC-32 of the whole file, read back)
static uint32_t s_up_pos;
static bool s_up_bad;
static uint8_t crc8(uint8_t c, const uint8_t *p, uint8_t n) {
    while (n--) {
        c ^= *p++;
        for (uint8_t i = 0; i < 8; ++i) c = c & 0x80 ? (uint8_t)(c << 1) ^ 0x07 : (uint8_t)(c << 1);
    }
    return c;
}
static int8_t b64(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
void CardReader::bgcode_upload(const char *arg) {
    while (*arg == ' ') ++arg;
    const char op = *arg++;
    if (op == 'O') {
        uint32_t size = strtoul(arg, (char **)&arg, 10);
        while (*arg == ' ') ++arg;
        if (file.isOpen() || !mounted || sdprinting) { SERIAL_ECHOLNPGM("M1101 busy"); return; }
        if (file.open(curDir, arg, O_READ)) { file.close(); SERIAL_ECHOLNPGM("M1101 exists"); return; }
        if (!file.createContiguous(curDir, arg, size)) { SERIAL_ECHOLNPGM("M1101 create failed"); return; }
        s_up_pos = 0;
        s_up_bad = false;
        SERIAL_ECHOLNPGM("M1101 open");
    } else if (op == 'D') {
        if (!file.isOpen() || s_up_bad) return;
        uint8_t buf[60], n = 0;
        uint16_t acc = 0;
        uint8_t bits = 0;
        for (int8_t v; (v = b64(*arg)) >= 0 && n < sizeof(buf); ++arg) {
            acc = (acc << 6) | v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                buf[n++] = acc >> bits;
            }
        }
        const uint8_t lo = (uint8_t)s_up_pos;
        if (n < 2 || crc8(crc8(0, &lo, 1), buf, n - 1) != buf[n - 1] ||
            file.write(buf, n - 1) != n - 1) {
            s_up_bad = true;
            printf_P(PSTR("M1101 resend %lu\n"), s_up_pos);
            return;
        }
        s_up_pos += n - 1;
    } else if (op == 'R') {
        uint32_t pos = strtoul(arg, nullptr, 10);
        if (!file.isOpen() || pos > s_up_pos || !file.seekSet(pos)) { SERIAL_ECHOLNPGM("M1101 bad offset"); return; }
        s_up_pos = pos;
        s_up_bad = false;
    } else if (op == 'C') {
        if (!file.isOpen()) return;
        file.sync();
        uint32_t size = file.fileSize(), crc = 0xFFFFFFFF;
        file.seekSet(0);
        uint8_t buf[64];
        for (int16_t n; (n = static_cast<BgFile &>(static_cast<SdBaseFile &>(file)).read(buf, sizeof(buf))) > 0;) {
            crc = bg_crc32(crc, buf, buf + n);
            manage_heater();
        }
        file.close();
        printf_P(PSTR("M1101 done size %lu written %lu crc %08lx\n"), size, s_up_pos, ~crc);
    }
}
#endif
#endif // BGCODE
