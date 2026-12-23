// Host test for Firmware/bgcode.cpp: converts a .bgcode with an in-memory temp file and counts card accesses
// the way the firmware glue does (back-references read just the bytes they need).
// usage: host in.bgcode out.gcode [slots]
#include "../../Firmware/bgcode.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static std::vector<uint8_t> g_in, g_tmp(65536 + 512);
static FILE *g_out;
static int g_cached = -1;
static unsigned long g_cache_reads, g_out_writes;

namespace bgcode {
bool io_in_read(uint32_t block, uint8_t *dst) {
    size_t off = (size_t)block * 512;
    if (off >= g_in.size()) return false;
    size_t n = g_in.size() - off < 512 ? g_in.size() - off : 512;
    memcpy(dst, &g_in[off], n);
    g_cached = -1; // SdFat may have used the cache for the FAT
    return true;
}
bool io_tmp_write(uint16_t block, const uint8_t *src) {
    if ((size_t)block * 512 + 512 > g_tmp.size()) return false;
    memcpy(&g_tmp[(size_t)block * 512], src, 512);
    return true;
}
bool io_tmp_peek(uint16_t block, uint16_t off, uint8_t n, uint8_t *dst) {
    if (off + n > 512 || (size_t)block * 512 + 512 > g_tmp.size()) return false;
    memcpy(dst, &g_tmp[(size_t)block * 512 + off], n);
    ++g_cache_reads;
    return true;
}
bool io_out_write(const uint8_t *src, uint16_t n) {
    g_cached = -1;
    ++g_out_writes;
    return fwrite(src, 1, n, g_out) == n;
}
bool io_progress(uint32_t) { return true; }
} // namespace bgcode

int main(int argc, char **argv) {
    if (argc < 3) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END);
    g_in.resize(ftell(f));
    fseek(f, 0, SEEK_SET);
    if (fread(g_in.data(), 1, g_in.size(), f) != g_in.size()) return 2;
    fclose(f);
    const int slots = argc > 3 ? atoi(argv[3]) : 2, out_size = argc > 4 ? atoi(argv[4]) : 512;
    if (slots < 2 || slots > bgcode::MAX_SLOTS || (out_size != 256 && out_size != 512)) return 2;
    g_out = fopen(argv[2], "wb");
    if (!g_out) return 2;
    static uint8_t mem[(1 + bgcode::MAX_SLOTS) * 512];
    bgcode::Ram ram;
    ram.in = mem;
    ram.nslots = slots;
    for (int i = 0; i < slots; ++i) ram.slot[i] = mem + 512 * (i + 1);
    static uint8_t obuf[512];
    ram.out = slots == bgcode::MAX_SLOTS ? obuf : nullptr;
    ram.out_size = out_size;
    bgcode::Stats st;
    bgcode::Result r = bgcode::convert(ram, g_in.size(), 129, &st);
    if (fclose(g_out) && r == bgcode::OK) r = bgcode::ERR_WRITE;
    unsigned long text_blocks = st.out_bytes / 512 + st.gcode_blocks; // + partial-block rewrite per G-code block
    printf("result %d blocks %lu in_reads %lu tmp_writes %lu miss_refs %lu peeks %lu text_bytes %lu "
           "text_block_writes~%lu\n",
           r, (unsigned long)st.gcode_blocks, (unsigned long)st.in_reads, (unsigned long)st.tmp_writes,
           (unsigned long)st.miss_reads, g_cache_reads, (unsigned long)st.out_bytes, text_blocks);
    return r;
}
