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

// SdBaseFile::read() is protected (SdFile reads through its G-code filter); the converter needs raw reads.
struct BgFile : public SdBaseFile {
    using SdBaseFile::read;
};

static BgFile *s_in;
static SdBaseFile *s_out;
static Sd2Card *s_card;
static uint32_t s_tmp_bgn;          // first raw block of the temp file
static uint32_t s_keepalive;
static uint32_t s_t[5]; // POC profile: ms in input reads, temp writes, back-reference reads, (unused), output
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
    return s_out->write(src, n) == (int16_t)n;
}
bool io_progress(uint32_t) {
    keepalive();
    return true;
}
} // namespace bgcode

static const char tmp_name[] PROGMEM = "BGTMP.TMP";
static const uint16_t TMP_BLOCKS = 129; // 64.5 KB: one G-code block (<= 64 KB of text)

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

    // borrow the idle planner buffer: 512 B input + 2 x 512 B window
    uint8_t *mem = reinterpret_cast<uint8_t *>(block_buffer);
    bgcode::Ram ram;
    ram.in = mem;
    ram.slot[0] = mem + 512;
    ram.slot[1] = mem + 1024;
    ram.nslots = 2;
    bgcode::Stats st;
    uint32_t t0 = _millis();
    memset(s_t, 0, sizeof(s_t));
    GPIOR0 = 1;
    bgcode::Result r = bgcode::convert(ram, in.fileSize(), TMP_BLOCKS, &st);
    GPIOR0 = 0;
    uint32_t t1 = _millis();
    memset(block_buffer, 0, sizeof(block_buffer[0]) * BLOCK_BUFFER_SIZE);

    in.close();
    if (r == bgcode::OK) out.close();
    else out.remove(); // no half-converted G-code on the card
    tmp.remove();
    printf_P(PSTR("bgcode: result %d %s, %lu ms, blocks %lu, in %lu, tmp w %lu, miss %lu, text %lu B\n"), r,
             oname, t1 - t0, st.gcode_blocks, st.in_reads, st.tmp_writes, st.miss_reads, st.out_bytes);
    printf_P(PSTR("bgcode: ms in %lu tmpw %lu miss %lu out %lu\n"), s_t[0], s_t[1], s_t[2], s_t[4]);
}
#endif // BGCODE
