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

namespace bgcode {

// Block types, compression and encodings as written by libbgcode (core.hpp).
static const uint16_t BLOCK_GCODE = 1, BLOCK_THUMBNAIL = 5;
static const uint16_t COMP_NONE = 0, COMP_HS_11_4 = 2, COMP_HS_12_4 = 3;
static const uint16_t ENC_NONE = 0, ENC_MEATPACK_COMMENTS = 2;

static const uint32_t crc_table[256] PROGMEM = {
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

// ---- input: ram.in holds file block s_blk; s_ip is the next byte ---------------------------------------
static const Ram *s_ram;
static Stats *s_st;
static uint32_t s_in_size;
static uint32_t s_blk;        // file block in ram.in, 0xFFFFFFFF = none
static const uint8_t *s_ip;   // next byte in ram.in
static const uint8_t *s_iend; // end of valid data in ram.in
static const uint8_t *s_crc_mark; // bytes before this are in s_crc
static uint32_t s_crc;
static bool s_err;

static void crc_update() {
    uint32_t c = s_crc;
    for (const uint8_t *p = s_crc_mark; p != s_ip; ++p) {
        c = (c >> 8) ^ pgm_read_dword(&crc_table[(uint8_t)c ^ *p]);
    }
    s_crc = c;
    s_crc_mark = s_ip;
}

static uint32_t in_pos() { return (s_blk << 9) + (uint16_t)(s_ip - s_ram->in); }

// Position the input at file offset pos (loads its block).
static bool in_seek(uint32_t pos) {
    uint32_t blk = pos >> 9;
    if (blk != s_blk) {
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
static uint8_t *s_tp, *s_tbuf; // text staging (on the stack of convert())
static uint8_t s_last;         // last text byte of this block, 0 = none yet
static bool s_add_space;
static bool mp_packing, mp_nospace, mp_cmd_active;
static uint8_t mp_char_buf, mp_cmd_count, mp_full_char_queue;
static uint16_t s_enc;

static bool text_flush() {
    uint16_t n = s_tp - s_tbuf;
    s_tp = s_tbuf;
    if (!n) return true;
    s_st->out_bytes += n;
    return io_out_write(s_tbuf, n);
}

static void __attribute__((noinline)) text_full() {
    if (!text_flush()) s_err = true;
}

BG_INLINE void text_put(uint8_t c) {
    *s_tp++ = c;
    s_last = c;
    if (s_tp == s_tbuf + TBUF) text_full();
}

// G-line parameters after which libbgcode puts a space back: X Y Z E F I J R S G P W H C A
static const uint8_t gparam[26] PROGMEM = {
    1 /*A*/, 0, 1 /*C*/, 0, 1 /*E*/, 1 /*F*/, 1 /*G*/, 1 /*H*/, 1 /*I*/, 1 /*J*/, 0, 0, 0,
    0, 0, 1 /*P*/, 0, 1 /*R*/, 1 /*S*/, 0, 0, 0, 1 /*W*/, 1 /*X*/, 1 /*Y*/, 1 /*Z*/,
};

BG_INLINE void text_char(uint8_t c) {
    if (c == 'G' && (s_last == 0 || s_last == '\n')) {
        s_add_space = true;
        text_put(c);
        return;
    }
    if (c == '\n') {
        s_add_space = false;
        if (s_last != '\n') text_put(c); // the first '\n' of a block always goes (s_last == 0)
        return;
    }
    if (c == ' ') s_add_space = false;
    else if (s_add_space && (uint8_t)(c - 'A') < 26 && pgm_read_byte(&gparam[c - 'A'])) text_put(' ');
    text_put(c);
}

static const char mp_tbl[16] PROGMEM = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '.', ' ', '\n', 'G', 'X', 0};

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

// ---- heatshrink -> ring (+ temp file) -> MeatPack -----------------------------------------------------
static uint32_t s_cleft;   // compressed bytes left in the block
static uint8_t s_wslot;    // ring slot being written
static uint16_t s_oblk;    // temp block being written (= complete blocks so far)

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
    if (!io_tmp_write(s_oblk, s_ram->slot[s_wslot])) s_err = true;
    ++s_st->tmp_writes;
    ++s_oblk;
    if (++s_wslot == s_ram->nslots) s_wslot = 0;
    return s_ram->slot[s_wslot];
}

static Result decode_block(uint32_t us, uint32_t cs, uint16_t comp, uint16_t enc) {
    s_cleft = cs;
    s_wslot = 0;
    s_oblk = 0;
    s_enc = enc;
    s_last = 0;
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
    return text_flush() ? OK : ERR_WRITE;
}

// ---- file walk ----------------------------------------------------------------------------------------
Result convert(const Ram &ram, uint32_t in_size, uint16_t tmp_blocks, Stats *stats) {
    s_ram = &ram;
    s_st = stats;
    memset(stats, 0, sizeof(*stats));
    s_in_size = in_size;
    uint8_t tbuf[TBUF];
    s_tbuf = s_tp = tbuf;
    s_blk = 0xFFFFFFFF;
    s_err = false;
    if (!in_seek(0)) return ERR_READ;

    // file header: "GCDE", version u32, checksum type u16
    if (in_u32() != 0x45444347UL) return ERR_FORMAT;
    if (in_u32() != 1) return ERR_UNSUPPORTED;
    uint16_t cks = in_u16();
    if (s_err || cks > 1) return ERR_FORMAT;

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
        if (type != BLOCK_GCODE) {
            // skip without reading (no CRC check)
            uint32_t next = in_pos() + (type == BLOCK_THUMBNAIL ? 6 : 2) + cs + (cks ? 4 : 0);
            if (next > in_size) return ERR_FORMAT;
            if (next == in_size) break;
            if (!in_seek(next)) return ERR_READ;
            continue;
        }
        uint16_t enc = in_u16();
        if (comp != COMP_NONE && comp != COMP_HS_11_4 && comp != COMP_HS_12_4) return ERR_UNSUPPORTED;
        if (enc > ENC_MEATPACK_COMMENTS) return ERR_UNSUPPORTED;
        if (us > (uint32_t)tmp_blocks * 512) return ERR_UNSUPPORTED;
        Result r = decode_block(us, cs, comp, enc);
        if (r != OK) return r;
        if (cks) {
            crc_update();
            uint32_t crc = ~s_crc;
            if (in_u32() != crc) return ERR_CRC;
        }
        if (in_pos() != blk_start + 10 + (comp ? 4 : 0) + cs + (cks ? 4 : 0)) return ERR_FORMAT;
        ++stats->gcode_blocks;
    }
    if (s_err) return ERR_READ;
    return OK;
}

} // namespace bgcode
