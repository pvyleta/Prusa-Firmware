// Binary G-code to plain G-code converter, see bgcode.h.
#include "bgcode.h"
#include <string.h>
#ifdef __AVR__
#include <avr/pgmspace.h>
#else
#define PROGMEM
#define pgm_read_dword(p) (*(p))
#define pgm_read_byte(p) (*(p))
#endif

#define BG_INLINE static inline __attribute__((always_inline))
// Converter state lives in .bss: the firmware glue lends only .noinit.bglend and the free stack.
#ifdef __AVR__
#define BG_STATE static
#else
#define BG_STATE static
#endif

namespace bgcode {

// Block types, compression and encodings as written by libbgcode (core.hpp).
static const uint16_t BLOCK_GCODE = 1, BLOCK_THUMBNAIL = 5;
static const uint16_t COMP_NONE = 0, COMP_HS_11_4 = 2, COMP_HS_12_4 = 3;
static const uint16_t ENC_NONE = 0, ENC_MEATPACK_COMMENTS = 2;

extern "C" {
extern const uint32_t bg_crc_table[256] PROGMEM;
const uint32_t bg_crc_table[256] PROGMEM __attribute__((used)) = {
    0x00000000, 0x77073096, 0xEE0E612C, 0x990951BA, 0x076DC419, 0x706AF48F, 0xE963A535, 0x9E6495A3,
    0x0EDB8832, 0x79DCB8A4, 0xE0D5E91E, 0x97D2D988, 0x09B64C2B, 0x7EB17CBD, 0xE7B82D07, 0x90BF1D91,
    0x1DB71064, 0x6AB020F2, 0xF3B97148, 0x84BE41DE, 0x1ADAD47D, 0x6DDDE4EB, 0xF4D4B551, 0x83D385C7,
    0x136C9856, 0x646BA8C0, 0xFD62F97A, 0x8A65C9EC, 0x14015C4F, 0x63066CD9, 0xFA0F3D63, 0x8D080DF5,
    0x3B6E20C8, 0x4C69105E, 0xD56041E4, 0xA2677172, 0x3C03E4D1, 0x4B04D447, 0xD20D85FD, 0xA50AB56B,
    0x35B5A8FA, 0x42B2986C, 0xDBBBC9D6, 0xACBCF940, 0x32D86CE3, 0x45DF5C75, 0xDCD60DCF, 0xABD13D59,
    0x26D930AC, 0x51DE003A, 0xC8D75180, 0xBFD06116, 0x21B4F4B5, 0x56B3C423, 0xCFBA9599, 0xB8BDA50F,
    0x2802B89E, 0x5F058808, 0xC60CD9B2, 0xB10BE924, 0x2F6F7C87, 0x58684C11, 0xC1611DAB, 0xB6662D3D,
    0x76DC4190, 0x01DB7106, 0x98D220BC, 0xEFD5102A, 0x71B18589, 0x06B6B51F, 0x9FBFE4A5, 0xE8B8D433,
    0x7807C9A2, 0x0F00F934, 0x9609A88E, 0xE10E9818, 0x7F6A0DBB, 0x086D3D2D, 0x91646C97, 0xE6635C01,
    0x6B6B51F4, 0x1C6C6162, 0x856530D8, 0xF262004E, 0x6C0695ED, 0x1B01A57B, 0x8208F4C1, 0xF50FC457,
    0x65B0D9C6, 0x12B7E950, 0x8BBEB8EA, 0xFCB9887C, 0x62DD1DDF, 0x15DA2D49, 0x8CD37CF3, 0xFBD44C65,
    0x4DB26158, 0x3AB551CE, 0xA3BC0074, 0xD4BB30E2, 0x4ADFA541, 0x3DD895D7, 0xA4D1C46D, 0xD3D6F4FB,
    0x4369E96A, 0x346ED9FC, 0xAD678846, 0xDA60B8D0, 0x44042D73, 0x33031DE5, 0xAA0A4C5F, 0xDD0D7CC9,
    0x5005713C, 0x270241AA, 0xBE0B1010, 0xC90C2086, 0x5768B525, 0x206F85B3, 0xB966D409, 0xCE61E49F,
    0x5EDEF90E, 0x29D9C998, 0xB0D09822, 0xC7D7A8B4, 0x59B33D17, 0x2EB40D81, 0xB7BD5C3B, 0xC0BA6CAD,
    0xEDB88320, 0x9ABFB3B6, 0x03B6E20C, 0x74B1D29A, 0xEAD54739, 0x9DD277AF, 0x04DB2615, 0x73DC1683,
    0xE3630B12, 0x94643B84, 0x0D6D6A3E, 0x7A6A5AA8, 0xE40ECF0B, 0x9309FF9D, 0x0A00AE27, 0x7D079EB1,
    0xF00F9344, 0x8708A3D2, 0x1E01F268, 0x6906C2FE, 0xF762575D, 0x806567CB, 0x196C3671, 0x6E6B06E7,
    0xFED41B76, 0x89D32BE0, 0x10DA7A5A, 0x67DD4ACC, 0xF9B9DF6F, 0x8EBEEFF9, 0x17B7BE43, 0x60B08ED5,
    0xD6D6A3E8, 0xA1D1937E, 0x38D8C2C4, 0x4FDFF252, 0xD1BB67F1, 0xA6BC5767, 0x3FB506DD, 0x48B2364B,
    0xD80D2BDA, 0xAF0A1B4C, 0x36034AF6, 0x41047A60, 0xDF60EFC3, 0xA867DF55, 0x316E8EEF, 0x4669BE79,
    0xCB61B38C, 0xBC66831A, 0x256FD2A0, 0x5268E236, 0xCC0C7795, 0xBB0B4703, 0x220216B9, 0x5505262F,
    0xC5BA3BBE, 0xB2BD0B28, 0x2BB45A92, 0x5CB36A04, 0xC2D7FFA7, 0xB5D0CF31, 0x2CD99E8B, 0x5BDEAE1D,
    0x9B64C2B0, 0xEC63F226, 0x756AA39C, 0x026D930A, 0x9C0906A9, 0xEB0E363F, 0x72076785, 0x05005713,
    0x95BF4A82, 0xE2B87A14, 0x7BB12BAE, 0x0CB61B38, 0x92D28E9B, 0xE5D5BE0D, 0x7CDCEFB7, 0x0BDBDF21,
    0x86D3D2D4, 0xF1D4E242, 0x68DDB3F8, 0x1FDA836E, 0x81BE16CD, 0xF6B9265B, 0x6FB077E1, 0x18B74777,
    0x88085AE6, 0xFF0F6A70, 0x66063BCA, 0x11010B5C, 0x8F659EFF, 0xF862AE69, 0x616BFFD3, 0x166CCF45,
    0xA00AE278, 0xD70DD2EE, 0x4E048354, 0x3903B3C2, 0xA7672661, 0xD06016F7, 0x4969474D, 0x3E6E77DB,
    0xAED16A4A, 0xD9D65ADC, 0x40DF0B66, 0x37D83BF0, 0xA9BCAE53, 0xDEBB9EC5, 0x47B2CF7F, 0x30B5FFE9,
    0xBDBDF21C, 0xCABAC28A, 0x53B39330, 0x24B4A3A6, 0xBAD03605, 0xCDD70693, 0x54DE5729, 0x23D967BF,
    0xB3667A2E, 0xC4614AB8, 0x5D681B02, 0x2A6F2B94, 0xB40BBE37, 0xC30C8EA1, 0x5A05DF1B, 0x2D02EF8D,
};
}
#define crc_table bg_crc_table

// ---- input: ram.in holds file block s_blk; s_ip is the next byte ---------------------------------------
BG_STATE const Ram *s_ram;
BG_STATE Stats *s_st;
BG_STATE uint32_t s_in_size;
BG_STATE uint32_t s_blk;        // file block in ram.in, 0xFFFFFFFF = none
BG_STATE const uint8_t *s_ip;   // next byte in ram.in
BG_STATE const uint8_t *s_iend; // end of valid data in ram.in
BG_STATE const uint8_t *s_crc_mark; // bytes before this are in s_crc
BG_STATE uint32_t s_crc;
BG_STATE uint32_t s_crc_end; // file offset where the block's CRC ends; 0 = none (AVR: whole blocks CRC'd on read)
BG_STATE bool s_err;

#ifdef __AVR__
extern "C" uint32_t bg_crc32(uint32_t c, const uint8_t *p, const uint8_t *end); // bgcode_asm.cpp
static void crc_update() {
    if (s_ip > s_crc_mark) { // else the bytes came in with their CRC (in_seek)
        s_crc = bg_crc32(s_crc, s_crc_mark, s_ip);
        s_crc_mark = s_ip;
    }
}
#else
static void crc_update() {
    uint32_t c = s_crc;
    for (const uint8_t *p = s_crc_mark; p != s_ip; ++p) {
        c = (c >> 8) ^ pgm_read_dword(&crc_table[(uint8_t)c ^ *p]);
    }
    s_crc = c;
    s_crc_mark = s_ip;
}
#endif

static uint32_t in_pos() { return (s_blk << 9) + (uint16_t)(s_ip - s_ram->in); }

// Position the input at file offset pos (loads its block).
static bool in_seek(uint32_t pos) {
    uint32_t blk = pos >> 9;
    if (blk != s_blk) {
#ifdef __AVR__
        // the next block, wholly inside the CRC: the CRC is computed while it comes in
        if (s_crc_end && blk == s_blk + 1 && !((uint16_t)pos & 511) && pos + 512 <= s_crc_end) {
            if (!io_in_read_crc(blk, s_ram->in, &s_crc)) return false;
            ++s_st->in_reads;
            s_blk = blk;
            s_iend = s_ram->in + 512;
            s_ip = s_ram->in;
            s_crc_mark = s_iend; // in s_crc already
            return true;
        }
#endif
        if (pos >= s_in_size || !io_in_read(blk, s_ram->in)) return false;
        ++s_st->in_reads;
        s_blk = blk;
        uint32_t left = s_in_size - (blk << 9);
        s_iend = s_ram->in + (left < 512 ? (uint16_t)left : 512);
    }
    s_ip = s_ram->in + ((uint16_t)pos & 511);
    s_crc_mark = s_ip;
    return true;
}

static uint8_t __attribute__((noinline)) in_refill() {
    crc_update();
    if (!in_seek((s_blk + 1) << 9) || s_ip == s_iend) {
        s_err = true;
        return 0;
    }
    return *s_ip++;
}

BG_INLINE uint8_t in_byte() {
    if (s_ip == s_iend) return in_refill();
    return *s_ip++;
}

static uint16_t in_u16() { uint16_t v = in_byte(); return v | ((uint16_t)in_byte() << 8); }
static uint32_t in_u32() { uint32_t v = in_u16(); return v | ((uint32_t)in_u16() << 16); }

// ---- MeatPack decode -> text -------------------------------------------------------------------------
// Port of libbgcode MeatPack::unbinarize(), state is per G-code block like there.
static const uint16_t TBUF = 64;
BG_STATE uint8_t *s_tp, *s_tbuf, *s_tend; // text staging: ram.out, or a small buffer on convert()'s stack
#if BG_GENERIC
BG_STATE uint16_t s_last;        // last text byte of this block, NO_TEXT = none yet (a text byte may be 0)
static const uint16_t NO_TEXT = 0x100;
BG_STATE bool s_add_space;
BG_STATE bool mp_packing, mp_nospace, mp_cmd_active;
BG_STATE uint8_t mp_char_buf, mp_cmd_count, mp_full_char_queue;
BG_STATE uint16_t s_enc;
#endif

static bool text_flush() {
    uint16_t n = s_tp - s_tbuf;
    s_tp = s_tbuf;
    if (!n) return true;
    s_st->out_bytes += n;
    return io_out_write(s_tbuf, n);
}

#if BG_GENERIC
static void __attribute__((noinline)) text_full() {
    if (!text_flush()) s_err = true;
}

BG_INLINE void text_put(uint8_t c) {
    *s_tp++ = c;
    s_last = c;
    if (s_tp == s_tend) text_full();
}

// G-line parameters after which libbgcode puts a space back: X Y Z E F I J R S G P W H C A
static const uint8_t gparam[26] PROGMEM = {
    1 /*A*/, 0, 1 /*C*/, 0, 1 /*E*/, 1 /*F*/, 1 /*G*/, 1 /*H*/, 1 /*I*/, 1 /*J*/, 0, 0, 0,
    0, 0, 1 /*P*/, 0, 1 /*R*/, 1 /*S*/, 0, 0, 0, 1 /*W*/, 1 /*X*/, 1 /*Y*/, 1 /*Z*/,
};

BG_INLINE void text_char(uint8_t c) {
    if (c == 'G' && (s_last == NO_TEXT || s_last == '\n')) {
        s_add_space = true;
        text_put(c);
        return;
    }
    if (c == '\n') {
        s_add_space = false;
        if (s_last != '\n') text_put(c); // the first '\n' of a block always goes (s_last == NO_TEXT)
        return;
    }
    if (c == ' ') s_add_space = false;
    else if (s_add_space && (uint8_t)(c - 'A') < 26 && pgm_read_byte(&gparam[c - 'A'])) text_put(' ');
    text_put(c);
}

#endif
extern "C" {
extern const char bg_mp_tbl[16] PROGMEM;
const char bg_mp_tbl[16] PROGMEM __attribute__((used)) = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '.', ' ', '\n', 'G', 'X', 0};
}
#define mp_tbl bg_mp_tbl
#if BG_GENERIC

BG_INLINE uint8_t mp_get_char(uint8_t c) {
    if (c == 0x0B && mp_nospace) return 'E';
    return pgm_read_byte(&mp_tbl[c]);
}

static void mp_rx(uint8_t c) {
    if (!mp_packing) {
        text_char(c);
        return;
    }
    if (mp_full_char_queue > 0) {
        text_char(c);
        if (mp_char_buf > 0) {
            text_char(mp_char_buf);
            mp_char_buf = 0;
        }
        --mp_full_char_queue;
        return;
    }
    if ((c & 0x0F) == 0x0F) {
        ++mp_full_char_queue;
        if ((c & 0xF0) == 0xF0) ++mp_full_char_queue;
        else mp_char_buf = mp_get_char(c >> 4);
        return;
    }
    uint8_t c0 = mp_get_char(c & 0x0F);
    text_char(c0);
    if (c0 != '\n') {
        if ((c & 0xF0) == 0xF0) ++mp_full_char_queue;
        else text_char(mp_get_char(c >> 4));
    }
}

// One decoded (MeatPacked) byte.
static void __attribute__((noinline)) mp_byte(uint8_t c) {
    if (s_enc == ENC_NONE) {
        text_put(c);
    } else if (c == 0xFF) {
        if (mp_cmd_count > 0) {
            mp_cmd_active = true;
            mp_cmd_count = 0;
        } else {
            ++mp_cmd_count;
        }
    } else if (mp_cmd_active) {
        switch (c) {
        case 251: mp_packing = true; break;   // EnablePacking
        case 250: mp_packing = false; break;  // DisablePacking
        case 247: mp_nospace = true; break;   // EnableNoSpaces
        case 246: mp_nospace = false; break;  // DisableNoSpaces
        case 249: mp_packing = false; break;  // ResetAll
        default: break;
        }
        mp_cmd_active = false;
    } else {
        if (mp_cmd_count > 0) {
            mp_rx(0xFF);
            mp_cmd_count = 0;
        }
        mp_rx(c);
    }
}

#endif
// ---- heatshrink -> ring (+ temp file) -> MeatPack -----------------------------------------------------
BG_STATE uint32_t s_cleft;   // compressed bytes left in the block
#if BG_GENERIC
BG_STATE uint8_t s_wslot;    // ring slot being written
BG_STATE uint16_t s_oblk;    // temp block being written (= complete blocks so far)

static uint8_t __attribute__((noinline)) fetch_slow() {
    if (!s_cleft) {
        s_err = true;
        return 0;
    }
    --s_cleft;
    return in_byte();
}

// Slot full: write it as temp block s_oblk and move on. Returns the next slot.
static uint8_t *__attribute__((noinline)) slot_done() {
    if (s_ram->nslots < MAX_SLOTS) { // with the whole window in RAM no reference reaches the temp file
        if (!io_tmp_write(s_oblk, s_ram->slot[s_wslot])) s_err = true;
        ++s_st->tmp_writes;
    }
    ++s_oblk;
    if (++s_wslot == s_ram->nslots) s_wslot = 0;
    return s_ram->slot[s_wslot];
}

static Result decode_block(uint32_t us, uint32_t cs, uint16_t comp, uint16_t enc) {
    s_cleft = cs;
    s_wslot = 0;
    s_oblk = 0;
    s_enc = enc;
    s_last = NO_TEXT;
    s_add_space = false;
    mp_packing = mp_nospace = mp_cmd_active = false;
    mp_char_buf = mp_cmd_count = mp_full_char_queue = 0;
    uint8_t *wp = s_ram->slot[0]; // write pointer, wleft bytes to the end of the slot
    uint16_t wleft = 512;
    uint32_t rem = us;            // bytes still to produce
    const uint16_t ring = (uint16_t)s_ram->nslots * 512;

#define EMIT(b)                                                                                                     \
    do {                                                                                                            \
        uint8_t b_ = (b);                                                                                           \
        *wp++ = b_;                                                                                                 \
        if (--wleft == 0) {                                                                                         \
            wp = slot_done();                                                                                       \
            wleft = 512;                                                                                            \
        }                                                                                                           \
        mp_byte(b_);                                                                                                \
    } while (0)

    if (comp == COMP_NONE) {
        for (; rem; --rem) {
            uint8_t b = in_byte();
            mp_byte(b);
        }
        s_cleft = 0;
        wleft = 512; // nothing in the ring, no temp file needed
    } else {
        // MSB-first bit reader: `bits` holds nb valid bits left-aligned
        uint8_t bits = 0, nb = 0;
#define FETCH() (s_cleft ? (--s_cleft, in_byte()) : fetch_slow())
        // n = 1..8 bits
#define GETN(n, out)                                                                                                \
    do {                                                                                                            \
        uint8_t n_ = (n);                                                                                           \
        if (nb >= n_) {                                                                                             \
            out = bits >> (8 - n_);                                                                                 \
            bits <<= n_;                                                                                            \
            nb -= n_;                                                                                               \
        } else {                                                                                                    \
            uint8_t v_ = nb ? (uint8_t)(bits >> (8 - n_)) : 0;                                                      \
            uint8_t x_ = FETCH();                                                                                   \
            uint8_t need_ = n_ - nb;                                                                                \
            out = v_ | (uint8_t)(x_ >> (8 - need_));                                                                \
            bits = (uint8_t)(x_ << need_);                                                                          \
            nb = 8 - need_;                                                                                         \
        }                                                                                                           \
    } while (0)
        const uint8_t wlo = comp == COMP_HS_11_4 ? 3 : 4; // window bits below the top 8
        while (rem && !s_err) {
            if (!nb) {
                bits = FETCH();
                nb = 8;
            }
            uint8_t tag = bits & 0x80;
            bits <<= 1;
            --nb;
            if (tag) {
                uint8_t lit;
                if (!nb) lit = FETCH();
                else GETN(8, lit);
                EMIT(lit);
                --rem;
                continue;
            }
            uint8_t hi, lo, c4;
            GETN(8, hi);
            GETN(wlo, lo);
            GETN(4, c4);
            uint16_t off = (((uint16_t)hi << wlo) | lo) + 1;
            uint8_t cnt = c4 + 1;
            uint32_t opos = us - rem;
            if (s_err || off > opos) return ERR_FORMAT;
            if (cnt > rem) cnt = (uint8_t)rem;
            rem -= cnt;
            uint32_t src = opos - off;
            if (off <= ring) {
                // still in the RAM ring: slot = current slot minus block distance
                int8_t sl = (int8_t)s_wslot - (int8_t)(s_oblk - (uint16_t)(src >> 9));
                while (sl < 0) sl += s_ram->nslots;
                const uint8_t *sp = s_ram->slot[sl] + ((uint16_t)src & 511);
                uint16_t sleft = 512 - ((uint16_t)src & 511);
                do {
                    uint8_t b = *sp++;
                    if (--sleft == 0) {
                        if (++sl == s_ram->nslots) sl = 0;
                        sp = s_ram->slot[sl];
                        sleft = 512;
                    }
                    EMIT(b);
                } while (--cnt);
            } else {
                // older than the ring: read just these bytes back from the temp file (complete blocks only)
                ++s_st->miss_reads;
                uint8_t tmp[16];
                uint16_t blk = (uint16_t)(src >> 9), o = (uint16_t)src & 511;
                uint8_t n1 = 512 - o < cnt ? (uint8_t)(512 - o) : cnt;
                if (!io_tmp_peek(blk, o, n1, tmp)) return ERR_READ;
                if (n1 < cnt && !io_tmp_peek(blk + 1, 0, cnt - n1, tmp + n1)) return ERR_READ;
                for (uint8_t k = 0; k < cnt; ++k) EMIT(tmp[k]);
            }
        }
#undef GETN
#undef FETCH
    }
#undef EMIT
    if (s_err) return ERR_READ;
    // skip padding of the compressed stream (keeps the CRC running)
    while (s_cleft) { in_byte(); --s_cleft; }
    if (s_err) return ERR_READ;
    return OK; // text stays in the buffer for the next block; convert() flushes the rest
}
#endif // BG_GENERIC

// ---- fast path: whole 4 KB window in RAM (8 slots), heatshrink 12/4 + MeatPackComments --------------
// Two stages with few live variables each, so they stay in registers: hs_fill() decodes heatshrink into the
// current 512 B ring slot, then mp_text() turns that slot's MeatPacked bytes into text.
// The bit reader keeps m = 1 << (8 - bits left) (0 = empty), so 8 bits that straddle two input bytes are
// one MUL.
struct Fast {
    uint32_t rem;        // MeatPacked bytes still to produce in this block
    uint32_t cleft;      // compressed bytes left (not yet fetched) at s_seg
    uint32_t opos;       // MeatPacked bytes produced before the current slot
    const uint8_t *seg, *lim; // input run: s_ip..lim may be fetched, seg = run start (for cleft)
    uint8_t bits, m;
    uint8_t wslot;
    uint8_t carry;       // bytes the last reference of the slot before already put into this one (bg_hs_run)
    uint8_t pend;        // back-reference bytes still to copy into the next slot
    uint16_t psrc;       // their ring index
    // MeatPack / text
    uint8_t *tp;
    const char *tbl;
    uint8_t packing, cmd_active, cmd_count, fq, cbuf, add_space, nl; // nl: 0 block start, 1 '\n', 2 other
};
BG_STATE Fast f;

// Next run of compressed input: returns the next byte, sets s_ip/f.seg/f.lim.
static uint8_t __attribute__((noinline)) fast_refill(const uint8_t *ip) {
    f.cleft -= (uint16_t)(ip - f.seg);
    s_ip = ip;
    if (!f.cleft) {
        s_err = true;
        f.seg = f.lim = s_ip;
        return 0;
    }
    if (s_ip == s_iend) {
        crc_update();
        if (!in_seek((s_blk + 1) << 9) || s_ip == s_iend) {
            s_err = true;
            f.seg = f.lim = s_ip;
            return 0;
        }
    }
    uint16_t av = s_iend - s_ip;
    f.seg = s_ip;
    f.lim = s_ip + (f.cleft < av ? (uint16_t)f.cleft : av);
    return *s_ip++;
}

#ifdef __AVR__
// hand-written loops in bgcode_asm.cpp; field offsets are fixed there
struct HsState {
    uint8_t *wp;
    const uint8_t *ip, *lim;
    uint8_t *wend;
    uint16_t wbase, vbase;    // wp + wbase = ring index, wp + vbase = bytes a reference may reach back
    uint8_t *ring;            // the 8 slots, one block
    uint8_t bits, m, err;
    uint8_t soft;             // a reference may run up to 15 B over wend (not in the last slot of the ring)
} __attribute__((packed));
struct MpState {
    const uint8_t *p, *end;
    uint8_t *tp, *oend;
    const char *tbl;
    uint8_t nl, add_space, fq, cbuf;
    uint8_t mode; // bit 0 packing, bit 1 one 0xFF seen (cmd_count), bit 2 command byte follows (cmd_active)
} __attribute__((packed));
extern "C" void bg_hs_run(HsState *s);
extern "C" void bg_mp_run(MpState *s);
#endif

// Fill ring slot f.wslot with up to 512 decoded bytes. Returns the number produced; on the AVR up to 15 more,
// which the last reference already put into the next slot (f.carry there).
static uint16_t __attribute__((noinline)) hs_fill() {
    uint8_t *const *slot = s_ram->slot;
    uint8_t *const sbase = slot[f.wslot];
    uint8_t *wp = sbase + f.carry;
    f.carry = 0;
    uint16_t room = f.rem < 512 ? (uint16_t)f.rem : 512;
    uint8_t *const wend = sbase + room;
    const bool last = room == f.rem;
    const uint16_t opos_lim = f.opos >= 4096 ? 4096 : (uint16_t)f.opos;
    const uint8_t *ip = s_ip, *lim = f.lim;
    uint8_t bits = f.bits, m = f.m;
#ifdef __AVR__
    const bool soft = !last && f.wslot != 7;
#endif
#define FETCH(x)                                                                                                    \
    do {                                                                                                            \
        if (ip != lim) x = *ip++;                                                                                   \
        else {                                                                                                      \
            x = fast_refill(ip);                                                                                    \
            ip = s_ip;                                                                                              \
            lim = f.lim;                                                                                            \
            if (s_err) goto out;                                                                                    \
        }                                                                                                           \
    } while (0)
#define GET8(x)                                                                                                     \
    do {                                                                                                            \
        if (!m) FETCH(x);                                                                                           \
        else {                                                                                                      \
            uint8_t y_;                                                                                             \
            FETCH(y_);                                                                                              \
            uint16_t p_ = (uint16_t)y_ * m;                                                                         \
            x = bits | (uint8_t)(p_ >> 8);                                                                          \
            bits = (uint8_t)p_;                                                                                     \
        }                                                                                                           \
    } while (0)
    {
        uint16_t src;
        uint8_t cnt;
        if (f.pend) {
            src = f.psrc;
            cnt = f.pend;
            goto copy;
        }
        while (wp < wend) {
#ifdef __AVR__
            if (lim - ip >= 4 && (soft || wend - wp >= 16)) {
                HsState hs = {wp, ip, lim, wend, (uint16_t)(((uint16_t)f.wslot << 9) - (uint16_t)sbase),
                              (uint16_t)(opos_lim - (uint16_t)sbase), slot[0], bits, m, 0, soft};
                bg_hs_run(&hs);
                wp = hs.wp;
                ip = hs.ip;
                bits = hs.bits;
                m = hs.m;
                if (hs.err) {
                    s_err = true;
                    goto out;
                }
                if (wp >= wend) break;
                if (lim - ip >= 4 && soft) continue; // (does not happen: it stops only at wend or short of input)
            }
#endif
            {
                if (!m) {
                    FETCH(bits);
                    m = 1;
                }
                uint8_t tag = bits & 0x80;
                bits <<= 1;
                m <<= 1;
                uint8_t a;
                GET8(a);
                if (tag) {
                    *wp++ = a;
                    continue;
                }
                uint8_t b;
                GET8(b);
                uint16_t off = (((uint16_t)a << 4) | (b >> 4)) + 1;
                cnt = (b & 0x0F) + 1;
                if (off > opos_lim + (uint16_t)(wp - sbase)) {
                    s_err = true;
                    goto out;
                }
                src = ((((uint16_t)f.wslot << 9) | (uint16_t)(wp - sbase)) - off) & 0x0FFF;
            }
        copy:
            {
                uint16_t space = wend - wp;
                uint8_t n = cnt <= space ? cnt : (uint8_t)space;
                f.pend = last ? 0 : cnt - n; // the block's end cuts a reference short
                uint8_t sl = src >> 9;
                const uint8_t *sp = slot[sl] + (src & 511);
                uint16_t sleft = 512 - (src & 511);
                f.psrc = (src + n) & 0x0FFF;
                do {
                    *wp++ = *sp++;
                    if (--sleft == 0) {
                        sl = (sl + 1) & 7;
                        sp = slot[sl];
                        sleft = 512;
                    }
                } while (--n);
            }
            if (f.pend) break;
        }
    }
out:
#undef GET8
#undef FETCH
    s_ip = ip;
    f.lim = lim;
    f.bits = bits;
    f.m = m;
    const uint16_t n = wp - sbase;
    return last && n > room ? room : n; // (a reference from the slot before may run past the block's end)
}
// text classes for libbgcode's space re-insertion
enum : uint8_t { TC_PLAIN = 0, TC_PARAM, TC_G, TC_NL, TC_SP };
extern "C" {
extern const uint8_t bg_tclass[128] PROGMEM;
const uint8_t bg_tclass[128] PROGMEM __attribute__((used)) = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, TC_NL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    TC_SP, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, TC_PARAM /*A*/, 0, TC_PARAM /*C*/, 0, TC_PARAM /*E*/, TC_PARAM /*F*/, TC_G /*G*/, TC_PARAM /*H*/,
    TC_PARAM /*I*/, TC_PARAM /*J*/, 0, 0, 0, 0, 0, TC_PARAM /*P*/, 0, TC_PARAM /*R*/, TC_PARAM /*S*/, 0, 0, 0,
    TC_PARAM /*W*/, TC_PARAM /*X*/, TC_PARAM /*Y*/, TC_PARAM /*Z*/, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
}
#define tclass bg_tclass
// MeatPack byte -> two bytes for bg_mp_run (bgcode_asm.cpp). Both nibbles digits or '.': the two characters.
// Else a class below ' ' and the one digit or '.' of the byte, if it has one:
// 1 newline first (the rest is ignored), 2 G + digit, 3 full character follows + digit, 4 X + digit,
// 5 digit + newline, 6 0xFF, 7 E/space + digit, 8 digit + E/space, 9 digit + full character follows, 10 others.
extern "C" {
extern const char bg_mp_pair[512] PROGMEM;
const char bg_mp_pair[512] PROGMEM __attribute__((used)) = {
    '0','0', '1','0', '2','0', '3','0', '4','0', '5','0', '6','0', '7','0',
    '8','0', '9','0', '.','0', 7,'0', 1,0, 2,'0', 4,'0', 3,'0',
    '0','1', '1','1', '2','1', '3','1', '4','1', '5','1', '6','1', '7','1',
    '8','1', '9','1', '.','1', 7,'1', 1,0, 2,'1', 4,'1', 3,'1',
    '0','2', '1','2', '2','2', '3','2', '4','2', '5','2', '6','2', '7','2',
    '8','2', '9','2', '.','2', 7,'2', 1,0, 2,'2', 4,'2', 3,'2',
    '0','3', '1','3', '2','3', '3','3', '4','3', '5','3', '6','3', '7','3',
    '8','3', '9','3', '.','3', 7,'3', 1,0, 2,'3', 4,'3', 3,'3',
    '0','4', '1','4', '2','4', '3','4', '4','4', '5','4', '6','4', '7','4',
    '8','4', '9','4', '.','4', 7,'4', 1,0, 2,'4', 4,'4', 3,'4',
    '0','5', '1','5', '2','5', '3','5', '4','5', '5','5', '6','5', '7','5',
    '8','5', '9','5', '.','5', 7,'5', 1,0, 2,'5', 4,'5', 3,'5',
    '0','6', '1','6', '2','6', '3','6', '4','6', '5','6', '6','6', '7','6',
    '8','6', '9','6', '.','6', 7,'6', 1,0, 2,'6', 4,'6', 3,'6',
    '0','7', '1','7', '2','7', '3','7', '4','7', '5','7', '6','7', '7','7',
    '8','7', '9','7', '.','7', 7,'7', 1,0, 2,'7', 4,'7', 3,'7',
    '0','8', '1','8', '2','8', '3','8', '4','8', '5','8', '6','8', '7','8',
    '8','8', '9','8', '.','8', 7,'8', 1,0, 2,'8', 4,'8', 3,'8',
    '0','9', '1','9', '2','9', '3','9', '4','9', '5','9', '6','9', '7','9',
    '8','9', '9','9', '.','9', 7,'9', 1,0, 2,'9', 4,'9', 3,'9',
    '0','.', '1','.', '2','.', '3','.', '4','.', '5','.', '6','.', '7','.',
    '8','.', '9','.', '.','.', 7,'.', 1,0, 2,'.', 4,'.', 3,'.',
    8,'0', 8,'1', 8,'2', 8,'3', 8,'4', 8,'5', 8,'6', 8,'7',
    8,'8', 8,'9', 8,'.', 10,0, 1,0, 10,0, 10,0, 10,0,
    5,'0', 5,'1', 5,'2', 5,'3', 5,'4', 5,'5', 5,'6', 5,'7',
    5,'8', 5,'9', 5,'.', 10,0, 1,0, 10,0, 10,0, 10,0,
    10,0, 10,0, 10,0, 10,0, 10,0, 10,0, 10,0, 10,0,
    10,0, 10,0, 10,0, 10,0, 1,0, 10,0, 10,0, 10,0,
    10,0, 10,0, 10,0, 10,0, 10,0, 10,0, 10,0, 10,0,
    10,0, 10,0, 10,0, 10,0, 1,0, 10,0, 10,0, 10,0,
    9,'0', 9,'1', 9,'2', 9,'3', 9,'4', 9,'5', 9,'6', 9,'7',
    9,'8', 9,'9', 9,'.', 10,0, 1,0, 10,0, 10,0, 6,0,
};
extern const char bg_mp_tbl_e[16] PROGMEM;
const char bg_mp_tbl_e[16] PROGMEM __attribute__((used)) = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '.', 'E', '\n', 'G', 'X', 0};
}
#define mp_tbl_e bg_mp_tbl_e

static bool __attribute__((noinline)) out_flush() {
    s_tp = s_tend;
    if (!text_flush()) return false;
    return true;
}

#ifdef __AVR__
// One text byte with libbgcode's space re-insertion (the bytes bg_mp_run leaves: commands, packing off, the
// end of the output buffer).
static bool tput(uint8_t c) {
    *f.tp++ = c;
    if (f.tp == s_tend) {
        if (!out_flush()) return false;
        f.tp = s_tbuf;
    }
    return true;
}
static bool tchar(uint8_t c) {
    const uint8_t k = c < 128 ? pgm_read_byte(&tclass[c]) : (uint8_t)TC_PLAIN;
    if (k == TC_NL) {
        f.add_space = 0;
        const uint8_t was = f.nl;
        f.nl = 1;
        return was == 1 || tput('\n');
    }
    if (k == TC_SP) f.add_space = 0;
    else if (k == TC_G && f.nl != 2) f.add_space = 1;
    else if (k != TC_PLAIN && f.add_space && !tput(' ')) return false;
    f.nl = 2;
    return tput(c);
}
static bool mp_data(uint8_t r) {
    if (!f.packing) return tchar(r);
    if (f.fq) {
        if (!tchar(r)) return false;
        if (f.cbuf) {
            const uint8_t b = f.cbuf;
            f.cbuf = 0;
            if (!tchar(b)) return false;
        }
        --f.fq;
        return true;
    }
    if ((r & 0x0F) == 0x0F) {
        ++f.fq;
        if ((r & 0xF0) == 0xF0) ++f.fq;
        else f.cbuf = pgm_read_byte(&f.tbl[r >> 4]);
        return true;
    }
    const uint8_t c0 = pgm_read_byte(&f.tbl[r & 0x0F]);
    if (!tchar(c0)) return false;
    if (c0 == '\n') return true;
    if ((r & 0xF0) == 0xF0) {
        ++f.fq;
        return true;
    }
    return tchar(pgm_read_byte(&f.tbl[r >> 4]));
}
// one MeatPacked byte through the whole state machine (a port of libbgcode MeatPack::unbinarize())
static bool __attribute__((noinline)) mp_slow(uint8_t c) {
    if (c == 0xFF) {
        if (f.cmd_count) {
            f.cmd_active = 1;
            f.cmd_count = 0;
        } else f.cmd_count = 1;
        return true;
    }
    if (f.cmd_active) {
        if (c == 251) f.packing = 1;
        else if (c == 250 || c == 249) f.packing = 0;
        else if (c == 247) f.tbl = mp_tbl_e;
        else if (c == 246) f.tbl = mp_tbl;
        f.cmd_active = 0;
        return true;
    }
    if (f.cmd_count) { // a lone 0xFF before c is data
        f.cmd_count = 0;
        if (!mp_data(0xFF)) return false;
    }
    return mp_data(c);
}
// MeatPacked bytes p..end -> text: bg_mp_run while at least 4 bytes of the text buffer are free (what one
// MeatPacked byte can give), else one byte through mp_slow(), which flushes the buffer
static bool __attribute__((noinline)) mp_text(const uint8_t *p, const uint8_t *end) {
    while (p != end) {
        if (f.tp == s_tend) { // bg_mp_run filled the buffer to its last byte (tput() flushes only its own bytes)
            if (!out_flush()) return false;
            f.tp = s_tbuf;
        }
        if (s_tend - f.tp >= 4) {
            MpState ms = {p, end, f.tp, s_tend, f.tbl, f.nl, f.add_space, f.fq, f.cbuf,
                          (uint8_t)(f.packing | f.cmd_count << 1 | f.cmd_active << 2)};
            bg_mp_run(&ms);
            p = ms.p;
            f.tp = ms.tp;
            f.tbl = ms.tbl;
            f.nl = ms.nl;
            f.add_space = ms.add_space;
            f.fq = ms.fq;
            f.cbuf = ms.cbuf;
            f.packing = ms.mode & 1;
            f.cmd_count = (ms.mode >> 1) & 1;
            f.cmd_active = (ms.mode >> 2) & 1;
            if (p == end) break;
            if (f.tp == s_tend) continue;
        }
        if (!mp_slow(*p++)) return false;
    }
    return true;
}
#else
// MeatPacked bytes p..end -> text. Fast path: packing on, no command pending; every other case goes through
// the full port of mp_byte()/mp_rx() below it.
static bool __attribute__((noinline)) mp_text(const uint8_t *p, const uint8_t *end) {
    uint8_t *tp = f.tp;
    uint8_t *const obuf = s_tbuf;
    uint8_t *const oend = s_tend;
    const char *tbl = f.tbl;
    uint8_t nl = f.nl, add_space = f.add_space, fq = f.fq, cbuf = f.cbuf;
    uint8_t slow = !f.packing || f.cmd_active || f.cmd_count;
#define PUT(c)                                                                                                      \
    do {                                                                                                            \
        *tp++ = (c);                                                                                                \
        if (tp == oend) {                                                                                           \
            if (!out_flush()) return false;                                                                         \
            tp = obuf;                                                                                              \
        }                                                                                                           \
    } while (0)
#define TCLASS(c_, k_)                                                                                              \
    do {                                                                                                            \
        if (k_ == TC_PLAIN) {                                                                                       \
            PUT(c_);                                                                                                \
            nl = 2;                                                                                                 \
        } else if (k_ == TC_NL) {                                                                                   \
            add_space = 0;                                                                                          \
            if (nl != 1) PUT('\n');                                                                                 \
            nl = 1;                                                                                                 \
        } else if (k_ == TC_SP) {                                                                                   \
            add_space = 0;                                                                                          \
            PUT(' ');                                                                                               \
            nl = 2;                                                                                                 \
        } else {                                                                                                    \
            if (k_ == TC_G && nl != 2) add_space = 1;                                                               \
            else if (add_space) PUT(' ');                                                                           \
            PUT(c_);                                                                                                \
            nl = 2;                                                                                                 \
        }                                                                                                           \
    } while (0)
#define TCHAR(ch)                                                                                                   \
    do {                                                                                                            \
        uint8_t cc_ = (ch);                                                                                         \
        uint8_t kk_ = cc_ < 128 ? pgm_read_byte(&tclass[cc_]) : TC_PLAIN;                                           \
        TCLASS(cc_, kk_);                                                                                           \
    } while (0)
    // one packed nibble (not 0xF): digits and '.' are plain text
#define NIB(n_)                                                                                                     \
    do {                                                                                                            \
        uint8_t nc_ = pgm_read_byte(&tbl[n_]);                                                                      \
        if (n_ <= 10) {                                                                                             \
            PUT(nc_);                                                                                               \
            nl = 2;                                                                                                 \
        } else {                                                                                                    \
            uint8_t nk_ = pgm_read_byte(&tclass[nc_]);                                                              \
            TCLASS(nc_, nk_);                                                                                       \
        }                                                                                                           \
    } while (0)
    while (p != end) {
        uint8_t c = *p++;
        if (!slow && c != 0xFF) {
            if (fq) {
                TCHAR(c);
                if (cbuf) {
                    TCHAR(cbuf);
                    cbuf = 0;
                }
                --fq;
                continue;
            }
            uint8_t lo = c & 0x0F, hi = c >> 4;
            if (lo == 0x0F) {
                ++fq;
                if (hi == 0x0F) ++fq;
                else cbuf = pgm_read_byte(&tbl[hi]);
                continue;
            }
            NIB(lo);
            if (lo == 12) continue; // '\n' ends the byte
            if (hi == 0x0F) ++fq;
            else NIB(hi);
            continue;
        }
        // 0xFF, commands, packing off: the full state machine
        if (c == 0xFF) {
            if (f.cmd_count) {
                f.cmd_active = 1;
                f.cmd_count = 0;
            } else f.cmd_count = 1;
            slow = 1;
            continue;
        }
        if (f.cmd_active) {
            if (c == 251) f.packing = 1;
            else if (c == 250 || c == 249) f.packing = 0;
            else if (c == 247) tbl = mp_tbl_e;
            else if (c == 246) tbl = mp_tbl;
            f.cmd_active = 0;
            slow = !f.packing || f.cmd_count; // (0xFF 0xFF 0xFF: one 0xFF is still pending)
            continue;
        }
        uint8_t r = c;
        if (f.cmd_count) {
            f.cmd_count = 0;
            r = 0xFF; // the lone 0xFF before c, then c
            --p;
        }
        slow = !f.packing;
        if (!f.packing) {
            TCHAR(r);
        } else if (fq) {
            TCHAR(r);
            if (cbuf) {
                TCHAR(cbuf);
                cbuf = 0;
            }
            --fq;
        } else if ((r & 0x0F) == 0x0F) {
            ++fq;
            if ((r & 0xF0) == 0xF0) ++fq;
            else cbuf = pgm_read_byte(&tbl[r >> 4]);
        } else {
            uint8_t c0 = pgm_read_byte(&tbl[r & 0x0F]);
            TCHAR(c0);
            if (c0 != '\n') {
                if ((r & 0xF0) == 0xF0) ++fq;
                else TCHAR(pgm_read_byte(&tbl[r >> 4]));
            }
        }
    }
#undef NIB
#undef TCHAR
#undef TCLASS
#undef PUT
    f.tp = tp;
    f.tbl = tbl;
    f.nl = nl;
    f.add_space = add_space;
    f.fq = fq;
    f.cbuf = cbuf;
    return true;
}
#endif

static Result decode_fast(uint32_t us, uint32_t cs) {
    memset(&f, 0, sizeof(f));
    f.rem = us;
    f.cleft = cs;
    f.tbl = mp_tbl;
    f.tp = s_tp;
    f.seg = s_ip;
    {
        uint16_t av = s_iend - s_ip;
        f.lim = s_ip + (cs < av ? (uint16_t)cs : av);
    }
    while (f.rem) {
        uint16_t n = hs_fill();
        if (s_err) return ERR_FORMAT;
        const uint8_t *sb = s_ram->slot[f.wslot];
        if (n >= 512) { // slot full; what is beyond it lies in the next slot already
            f.carry = n - 512;
            n = 512;
        }
        if (!mp_text(sb, sb + n)) return ERR_WRITE;
        f.rem -= n;
        f.opos += n;
        if (n == 512) f.wslot = (f.wslot + 1) & 7;
    }
    f.cleft -= (uint16_t)(s_ip - f.seg);
    s_cleft = f.cleft;
    s_tp = f.tp;
    while (s_cleft) { in_byte(); --s_cleft; }
    return s_err ? ERR_READ : OK;
}
// ---- file walk ----------------------------------------------------------------------------------------
static Result convert_run(const Ram &ram, uint32_t in_size, uint16_t tmp_blocks, Stats *stats);
#if BG_GENERIC
// without ram.out: a small text buffer on the stack (only then, so that conversion mode's stack stays small)
static __attribute__((noinline)) Result convert_tbuf(const Ram &ram, uint32_t in_size, uint16_t tmp_blocks,
                                                     Stats *stats) {
    uint8_t tbuf[TBUF];
    s_tbuf = s_tp = tbuf;
    s_tend = tbuf + TBUF;
    return convert_run(ram, in_size, tmp_blocks, stats);
}
#endif
Result convert(const Ram &ram, uint32_t in_size, uint16_t tmp_blocks, Stats *stats) {
    s_ram = &ram;
    s_st = stats;
    memset(stats, 0, sizeof(*stats));
    s_in_size = in_size;
#if BG_GENERIC
    if (!ram.out) return convert_tbuf(ram, in_size, tmp_blocks, stats);
#else
    if (!ram.out || ram.nslots != MAX_SLOTS) return ERR_UNSUPPORTED;
#ifdef __AVR__
    for (uint8_t i = 1; i < MAX_SLOTS; ++i) // bg_hs_run takes the ring as one block
        if (ram.slot[i] != ram.slot[0] + 512 * i) return ERR_UNSUPPORTED;
#endif
#endif
    s_tbuf = s_tp = ram.out;
    s_tend = ram.out + ram.out_size;
    return convert_run(ram, in_size, tmp_blocks, stats);
}
static Result convert_run(const Ram &ram, uint32_t in_size, uint16_t tmp_blocks, Stats *stats) {
    s_blk = 0xFFFFFFFF;
    s_err = false;
    s_crc_end = 0;
    if (!in_seek(0)) return ERR_READ;

    // file header: "GCDE", version u32, checksum type u16
    if (in_u32() != 0x45444347UL) return ERR_FORMAT;
    if (in_u32() != 1) return ERR_UNSUPPORTED;
    uint16_t cks = in_u16();
    if (s_err || cks > 1) return ERR_FORMAT;
    stats->checked = cks;

    for (;;) {
        uint32_t blk_start = in_pos();
        if (blk_start >= in_size) break;
        if (!io_progress(blk_start)) return ERR_ABORT;
        s_crc = 0xFFFFFFFF;
        s_crc_mark = s_ip;
        uint16_t type = in_u16();
        uint16_t comp = in_u16();
        uint32_t us = in_u32();
        uint32_t cs = comp ? in_u32() : us;
        if (s_err) return ERR_READ;
        // the whole block must be in the file; subtracting, since a damaged cs could wrap a sum around
        const uint8_t tail = (type == BLOCK_THUMBNAIL ? 6 : 2) + (cks ? 4 : 0);
        const uint32_t left = in_size - in_pos();
        if (in_pos() > in_size || left < tail || left - tail < cs) return ERR_FORMAT;
        if (type != BLOCK_GCODE) {
            // skip without reading (no CRC check: nothing of it goes into the output)
            const uint32_t next = in_pos() + tail + cs;
            if (next == in_size) break;
            if (!in_seek(next)) return ERR_READ;
            continue;
        }
        uint16_t enc = in_u16();
        s_crc_end = cks ? in_pos() + cs : 0;
#if BG_GENERIC
        if (comp != COMP_NONE && comp != COMP_HS_11_4 && comp != COMP_HS_12_4) return ERR_UNSUPPORTED;
        if (enc > ENC_MEATPACK_COMMENTS) return ERR_UNSUPPORTED;
        if (us > (uint32_t)tmp_blocks * 512) return ERR_UNSUPPORTED;
        Result r = ram.out && ram.nslots == 8 && comp == COMP_HS_12_4 && enc == ENC_MEATPACK_COMMENTS
                       ? decode_fast(us, cs)
                       : decode_block(us, cs, comp, enc);
#else
        (void)tmp_blocks;
        if (comp != COMP_HS_12_4 || enc != ENC_MEATPACK_COMMENTS) return ERR_UNSUPPORTED; // PrusaSlicer's default
        Result r = decode_fast(us, cs);
#endif
        if (r != OK) return r;
        s_crc_end = 0;
        if (cks) {
            crc_update();
            uint32_t crc = ~s_crc;
            if (in_u32() != crc) return ERR_CRC;
        }
        if (in_pos() != blk_start + 10 + (comp ? 4 : 0) + cs + (cks ? 4 : 0)) return ERR_FORMAT;
        ++stats->gcode_blocks;
    }
    if (s_err) return ERR_READ;
    return text_flush() ? OK : ERR_WRITE; // the last, partial buffer
}

} // namespace bgcode
