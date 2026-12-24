// simavr host for avr_bench.cpp: serves the converter's I/O from files, counts cycles and a PC profile.
// usage: bench_host avr_bench.elf in.bgcode out.txt slots
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/sim_io.h>

static avr_t *avr;
static unsigned a_mbox, a_insize;
static unsigned char *in; static long in_n;
static unsigned char tmp[129 * 512];
static FILE *out;
static int slots;
static uint64_t t0, t1;
static int timing;

static unsigned sym(const char *elf, const char *name) {
    char cmd[512]; snprintf(cmd, sizeof cmd, "avr-nm %s", elf);
    FILE *nm = popen(cmd, "r"); char line[256]; unsigned a = 0;
    while (fgets(line, sizeof line, nm)) { unsigned v; char t, n[200];
        if (sscanf(line, "%x %c %199s", &v, &t, n) == 3 && !strcmp(n, name)) a = v; }
    pclose(nm); return a;
}
static uint32_t rd(unsigned a, int n) { uint32_t v = 0; for (int i = n - 1; i >= 0; --i) v = v << 8 | avr->data[a + i]; return v; }

static void on_cmd(struct avr_t *a, avr_io_addr_t addr, uint8_t c, void *p) {
    (void)a; (void)addr; (void)p;
    unsigned ptr = rd(a_mbox, 2); uint32_t arg = rd(a_mbox + 2, 4); unsigned n = rd(a_mbox + 6, 2);
    int ok = 1;
    switch (c) {
    case 1: { long off = (long)arg * 512; if (off >= in_n) { ok = 0; break; }
              long k = in_n - off < 512 ? in_n - off : 512; memcpy(avr->data + ptr, in + off, k); break; }
    case 2: memcpy(tmp + arg * 512, avr->data + ptr, 512); break;
    case 3: memcpy(avr->data + ptr, tmp + (arg >> 16) * 512 + ((arg >> 5) & 511), arg & 31); break;
    case 5: ok = fwrite(avr->data + ptr, 1, n, out) == n; break;
    case 6: avr->data[a_insize] = in_n; avr->data[a_insize + 1] = in_n >> 8; avr->data[a_insize + 2] = in_n >> 16;
            avr->data[a_insize + 3] = in_n >> 24; avr->data[a_mbox + 2] = slots; avr->data[a_mbox + 3] = 0;
            avr->data[a_mbox + 4] = 0; avr->data[a_mbox + 5] = 0; break;
    case 7: t0 = avr->cycle; timing = 1; break;
    case 8: t1 = avr->cycle; timing = 0; break;
    }
    avr->data[a_mbox + 8] = ok;
}

int main(int argc, char **argv) {
    if (argc < 5) return 2;
    FILE *f = fopen(argv[2], "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); in_n = ftell(f); fseek(f, 0, SEEK_SET);
    in = malloc(in_n); if (fread(in, 1, in_n, f) != (size_t)in_n) return 2; fclose(f);
    out = fopen(argv[3], "wb"); if (!out) return 2;
    slots = atoi(argv[4]);
    elf_firmware_t fw; memset(&fw, 0, sizeof fw);
    if (elf_read_firmware(argv[1], &fw)) return 1;
    avr = avr_make_mcu_by_name("atmega2560"); avr_init(avr); avr->frequency = 16000000; avr_load_firmware(avr, &fw);
    a_mbox = sym(argv[1], "mbox") - 0x800000; a_insize = sym(argv[1], "in_size") - 0x800000;
    avr_register_io_write(avr, 0x3E, on_cmd, NULL); // GPIOR0
    static uint64_t prof[1 << 17];
    int st = cpu_Running;
    while (st != cpu_Done && st != cpu_Crashed) {
        uint32_t pc = avr->pc; uint64_t c = avr->cycle;
        st = avr_run(avr);
        if (timing) prof[(pc >> 1) & ((1 << 17) - 1)] += avr->cycle - c;
        if (avr->state == cpu_Sleeping && !avr->sreg[S_I]) break;
    }
    if (fclose(out)) { fprintf(stderr, "output not written\n"); return 2; }
    if (!t1) { printf("crashed: the converter did not return (pc %x)\n", (unsigned)avr->pc); return 3; }
    printf("result %d, cycles %llu = %.2f s at 16 MHz\n", avr->data[sym(argv[1], "result") - 0x800000],
           (unsigned long long)(t1 - t0), (t1 - t0) / 16e6);
    // profile per function (avr-nm -S, text symbols)
    char cmd[512]; snprintf(cmd, sizeof cmd, "avr-nm -S -C --size-sort %s", argv[1]);
    FILE *nm = popen(cmd, "r"); char line[512];
    while (fgets(line, sizeof line, nm)) {
        unsigned v, s; char t; char n[400];
        if (sscanf(line, "%x %x %c %399[^\n]", &v, &s, &t, n) != 4 || (t != 'T' && t != 't')) continue;
        uint64_t sum = 0; for (unsigned w = v >> 1; w < (v + s) >> 1; ++w) sum += prof[w];
        if (sum * 100 > (t1 - t0)) printf("%5.1f %%  %s\n", 100.0 * sum / (t1 - t0), n);
    }
    pclose(nm);
    return 0;
}
