// AVR side of the CPU benchmark: Firmware/bgcode.cpp with "free" I/O. Every hook hands the request to the
// simavr host (bench_host.c) through a mailbox and a write to GPIOR0, so only the converter's own cycles count.
#include <avr/io.h>
#include <avr/sleep.h>
#include <avr/interrupt.h>
#include "../../Firmware/bgcode.h"

struct Mbox {
    uint8_t *ptr;
    uint32_t arg;
    uint16_t n;
    uint8_t ok;
};
volatile Mbox mbox;
static uint8_t mem[512 * (2 + bgcode::MAX_SLOTS)];
bgcode::Stats stats;
volatile uint8_t result;
volatile uint32_t in_size;

static bool cmd(uint8_t c, uint8_t *p, uint32_t a, uint16_t n) {
    mbox.ptr = p;
    mbox.arg = a;
    mbox.n = n;
    GPIOR0 = c;
    return mbox.ok;
}
namespace bgcode {
bool io_in_read(uint32_t block, uint8_t *dst) { return cmd(1, dst, block, 512); }
extern "C" uint32_t bg_crc32(uint32_t c, const uint8_t *p, const uint8_t *end); // bgcode_asm.cpp
bool io_in_read_crc(uint32_t block, uint8_t *dst, uint32_t *crc) {
    if (!io_in_read(block, dst)) return false;
    *crc = bg_crc32(*crc, dst, dst + 512);
    return true;
}
bool io_tmp_write(uint16_t block, const uint8_t *src) {
    return cmd(2, (uint8_t *)src, block, 512);
}
bool io_tmp_peek(uint16_t block, uint16_t off, uint8_t n, uint8_t *dst) {
    (void)off; (void)n;
    return cmd(3, dst, ((uint32_t)block << 16) | ((uint32_t)off << 5) | n, 0);
}
bool io_out_write(const uint8_t *src, uint16_t n) { return cmd(5, (uint8_t *)src, 0, n); }
bool io_progress(uint32_t) { return true; }
} // namespace bgcode

int main() {
    cmd(6, 0, 0, 0); // host fills in_size and nslots
    bgcode::Ram ram;
    ram.in = mem;
    ram.nslots = (uint8_t)mbox.arg;
    for (uint8_t i = 0; i < ram.nslots; ++i) ram.slot[i] = mem + 512 * (i + 1);
    ram.out = ram.nslots == bgcode::MAX_SLOTS ? mem + 512 * (1 + bgcode::MAX_SLOTS) : nullptr;
    ram.out_size = 512;
    bgcode::Stats st;
    cmd(7, 0, 0, 0); // start timing
    result = bgcode::convert(ram, in_size, 129, &st);
    cmd(8, 0, 0, 0); // stop timing
    stats = st;
    asm volatile("" ::: "memory");
    cli();
    sleep_mode();
}
