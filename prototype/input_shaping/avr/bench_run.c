// simavr runner for bench_exc: runs to the final sleep, prints bench[] (symbol name given)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    elf_firmware_t f; memset(&f, 0, sizeof(f));
    if (elf_read_firmware(argv[1], &f)) return 1;
    avr_t *avr = avr_make_mcu_by_name("atmega2560");
    avr_init(avr); avr->frequency = 16000000; avr_load_firmware(avr, &f);
    int st = cpu_Running;
    while (st != cpu_Done && st != cpu_Crashed && avr->cycle < 16000000ull * 20) { st = avr_run(avr); if (avr->state == cpu_Sleeping && !avr->sreg[S_I]) break; }
    // (the last results are written right before the sleep; simavr is done at a sleep with interrupts off)
    if (avr->state != cpu_Sleeping && avr->state != cpu_Done) { printf("FAIL the benchmark did not end\n"); return 1; }
    // the address of the symbol argv[2], from avr-nm
    char cmd[512]; snprintf(cmd, sizeof(cmd), "avr-nm %s", argv[1]);
    FILE *nm = popen(cmd, "r");
    unsigned a = 0; char line[256];
    while (nm && fgets(line, sizeof(line), nm)) {
        unsigned v; char t, name[200];
        if (sscanf(line, "%x %c %199s", &v, &t, name) == 3 && !strcmp(name, argv[2])) a = v - 0x800000;
    }
    if (nm) pclose(nm);
    if (!a) { fprintf(stderr, "no symbol %s\n", argv[2]); return 1; }
    const char *name[3] = {"sweep (no shaper, excitation)", "MZV, no change", "MZV, change pending"};
    unsigned mxs[3];
    for (int k = 0; k < 3; ++k) {
        const unsigned mx = avr->data[a + 4 * k] | avr->data[a + 4 * k + 1] << 8, mean = avr->data[a + 4 * k + 2] | avr->data[a + 4 * k + 3] << 8;
        mxs[k] = mx;
        printf("producer %s: max %.1f us, mean %.1f us\n", name[k], mx / 16.0, mean / 16.0);
    }
    printf("change: fts_set_taps_live %u, made %u ticks after the stop\n", avr->data[a + 12], avr->data[a + 14]);
    const unsigned ex = avr->data[a + 16] | avr->data[a + 17] << 8;
    printf("exc_tick: max %.1f us\n", ex / 16.0);
    // limits: a pending change costs at most 10 us more a tick, exc_tick at most 25 us
    int fail = 0;
    if (avr->data[a + 12] != 1 || avr->data[a + 14] == 0) { printf("FAIL change not made after the stop\n"); fail = 1; }
    if (mxs[2] > mxs[1] + 10 * 16) { printf("FAIL pending change costs more than 10 us a tick\n"); fail = 1; }
    if (ex > 25 * 16) { printf("FAIL exc_tick over 25 us\n"); fail = 1; }
    // FTS_HOMING: the start from rest that makes a pending change, at most 150 us more
    const unsigned rc = avr->data[a + 18] | avr->data[a + 19] << 8, r0 = avr->data[a + 20] | avr->data[a + 21] << 8;
    if (r0) {
        printf("start from rest: %.1f us, making a pending change %.1f us\n", r0 / 16.0, rc / 16.0);
        if (rc > r0 + 150 * 16) { printf("FAIL the change at a start costs more than 150 us\n"); fail = 1; }
    }
    printf("producer cost: %s\n", fail ? "FAILED" : "ok");
    return fail;
}
