// simavr runner: executes the AVR harness cycle-accurately, logs every step edge and measures
// how much CPU time the stepper takes away from the main loop.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/avr_ioport.h>

static avr_t *avr;
static FILE *out;
static uint8_t dirs;
static avr_cycle_count_t isr_start, isr_total, isr_max, prod_start, prod_total, prod_max, isr_in_prod;
static unsigned long isr_calls, prod_calls, bnd_calls;
static avr_cycle_count_t bnd_start, bnd_total, bnd_max;
static int isr_open, prod_open, bnd_open;
static int done, calib_done;
static avr_cycle_count_t t_calib, t_first_step, t_last_step;
static unsigned long nsteps;

static void step_hook(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq; (void)value;
    int axis = (int)(long)param;
    if (!calib_done) return; // port initialisation, not a step
    if (!t_first_step) t_first_step = avr->cycle;
    t_last_step = avr->cycle;
    ++nsteps;
    if (out) fprintf(out, "%llu,%d,%d\n", (unsigned long long)avr->cycle, axis, (dirs >> axis) & 1 ? -1 : 1);
}
static void dir_hook(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq;
    int axis = (int)(long)param;
    if (value) dirs |= 1 << axis; else dirs &= ~(1 << axis);
}
static void dbg_hook(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq;
    int which = (int)(long)param;
    if ((which <= 1 || which == 4) && !t_first_step) return; // only measure while moving
    if (which == 0) {
        if (value) { isr_start = avr->cycle; ++isr_calls; isr_open = 1; }
        else if (isr_open) { avr_cycle_count_t d = avr->cycle - isr_start; isr_open = 0; isr_total += d; if (d > isr_max) isr_max = d; isr_in_prod += d; }
    } else if (which == 4) {
        if (value) { bnd_start = avr->cycle; ++bnd_calls; bnd_open = 1; }
        else if (bnd_open) { avr_cycle_count_t d = avr->cycle - bnd_start; bnd_open = 0; bnd_total += d; if (d > bnd_max) bnd_max = d; isr_in_prod += d; }
    } else if (which == 1) {
        if (value) { prod_start = avr->cycle; isr_in_prod = 0; ++prod_calls; prod_open = 1; }
        else if (prod_open) { avr_cycle_count_t d = avr->cycle - prod_start - isr_in_prod; prod_open = 0; prod_total += d; if (d > prod_max) prod_max = d; }
    } else if (which == 2) { if (value && !calib_done) { calib_done = 1; t_calib = avr->cycle; } }
    else if (which == 3) { if (value) done = 1; }
}

static uint32_t rd32(uint32_t addr)
{
    return avr->data[addr] | (avr->data[addr + 1] << 8) | ((uint32_t)avr->data[addr + 2] << 16) | ((uint32_t)avr->data[addr + 3] << 24);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: simrun fw.elf spin_addr_hex [trace.csv]\n"); return 2; }
    elf_firmware_t f; memset(&f, 0, sizeof(f));
    if (elf_read_firmware(argv[1], &f)) return 1;
    uint32_t spin_addr = strtoul(argv[2], 0, 16) & 0xFFFF;
    avr = avr_make_mcu_by_name("atmega2560");
    avr_init(avr);
    avr->frequency = 16000000;
    avr_load_firmware(avr, &f);
    if (argc > 3) out = fopen(argv[3], "w");
    for (long i = 0; i < 4; ++i) {
        avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('C'), i), step_hook, (void *)i);
        avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('L'), i), dir_hook, (void *)i);
    }
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('A'), 0), dbg_hook, (void *)0L);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('A'), 1), dbg_hook, (void *)1L);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('A'), 2), dbg_hook, (void *)4L);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('B'), 0), dbg_hook, (void *)2L);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('B'), 1), dbg_hook, (void *)3L);

    // main-loop speed without interrupts
    while (!calib_done) avr_run(avr);
    double spin_per_cycle = (double)rd32(spin_addr) / (double)t_calib;
    // run, sampling the main loop counter every 10 ms
    avr_cycle_count_t win = 160000, next = avr->cycle + win;
    uint32_t last = rd32(spin_addr);
    double worst = 0; avr_cycle_count_t worst_at = 0;
    avr_cycle_count_t limit = avr->cycle + 16000000ull * 60;
    uint32_t spin_at_first = 0; int have_first = 0;
    uint32_t spin_at_last = 0; avr_cycle_count_t seen_last = 0;
    while (!done && avr->cycle < limit) {
        avr_run(avr);
        if (t_first_step && !have_first) { have_first = 1; spin_at_first = rd32(spin_addr); }
        if (t_last_step != seen_last) { seen_last = t_last_step; spin_at_last = rd32(spin_addr); }
        if (avr->cycle >= next) {
            uint32_t s = rd32(spin_addr);
            double load = 1.0 - (double)(s - last) / (spin_per_cycle * (double)(avr->cycle - (next - win)));
            if (load > worst) { worst = load; worst_at = avr->cycle; }
            if (getenv("FTS_PROFILE")) { static unsigned long li, lb, lp; static avr_cycle_count_t pt; fprintf(stderr, "%.3f %.1f isr %lu bnd %lu prod %lu prod_us %.0f\n", avr->cycle / 16e6, 100 * load, isr_calls - li, bnd_calls - lb, prod_calls - lp, (prod_total - pt) / 16.0); li = isr_calls; lb = bnd_calls; lp = prod_calls; pt = prod_total; }
            last = s; next = avr->cycle + win;
        }
    }
    double motion_cycles = (double)(t_last_step - t_first_step);
    double mean = 1.0 - (double)(spin_at_last - spin_at_first) / (spin_per_cycle * motion_cycles);
    printf("steps: %lu over %.3f s\n", nsteps, motion_cycles / 16e6);
    printf("stepper CPU load, mean over the motion: %.1f %%\n", 100 * mean);
    printf("stepper CPU load, worst 10 ms window:  %.1f %% (at %.3f s)\n", 100 * worst, worst_at / 16e6);
    printf("step ISR body: %lu calls, mean %.1f us, max %.1f us\n", isr_calls, isr_total / 16.0 / isr_calls, isr_max / 16.0);
    printf("producer body: %lu calls, mean %.1f us, max %.1f us (own time, preemption removed)\n", prod_calls, prod_total / 16.0 / (prod_calls ? prod_calls : 1), prod_max / 16.0);
    printf("tick boundary: %lu calls, mean %.1f us, max %.1f us (interrupts off)\n", bnd_calls, bnd_total / 16.0 / (bnd_calls ? bnd_calls : 1), bnd_max / 16.0);
    printf("%s\n", done ? "finished" : "TIMEOUT");
    if (out) fclose(out);
    return done ? 0 : 1;
}
