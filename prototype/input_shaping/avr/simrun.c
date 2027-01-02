// simavr runner: executes an AVR harness cycle-accurately, logs every step edge and measures
// exactly how much CPU time the Timer1 interrupts take (vector entry to return, so register
// saving and restoring is included). Works for the FTS harness and the stock-ISR harness.
//
// Harness contract: steps toggle PORTC0..3, directions on PORTL0..3 (1 = negative),
// PORTB0 goes high when the timer is started, PORTB1 when all motion is done.
// FTS_STALL=<addr>: crash detection test, see stall_poll().
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/avr_ioport.h>

#define VEC_COMPA (17 * 4)
#define VEC_COMPB (18 * 4)
#define VEC_COMPC (19 * 4)

static avr_t *avr;
static FILE *out;
static uint8_t dirs;
static int done, started;
static avr_cycle_count_t t_first_step, t_last_step;
static unsigned long nsteps;
// E steps made by compare B with interrupts still off (the E fast path) although an X or Y step
// interrupt was already waiting at its entry: that X / Y step waits for the whole fast path
static unsigned long e_ahead_of_xy;

typedef struct { int vec; avr_cycle_count_t start, nested; uint32_t ret_pc; uint16_t sp; int open, xyw; } frame_t;
static frame_t fr[8];
static int depth;
typedef struct { unsigned long calls; avr_cycle_count_t total, max; } stat_t;
static stat_t st_a, st_b, st_c;      // own time per vector while moving
static stat_t st_b_off;       // COMPB from its vector until it enables interrupts (or returns)
static avr_cycle_count_t busy_total; // all interrupt time while moving
static avr_cycle_count_t win_busy;

// Crash detection test (FTS_STALL=<address of the stall latch>): the TMC2130 stall outputs
// (PK2 X, PK7 Y, low active) are pulled low for STALL_W cycles, X and Y in turn every STALL_P
// cycles (not a multiple of the 1 ms tick, so the pulses fall at every phase of it). A pulse
// is expected to be caught when its axis made a step inside it (from STALL_LEAD cycles after
// its start: the step interrupt may sample the pin before it makes the step): the latch bit of
// that axis must be set by STALL_SLACK cycles after its end (a timed step may preempt the
// sampling interrupt between its read and its write). The test clears the latch afterwards (the
// firmware's tick does), and a bit set while no pulse runs counts as spurious.
#define STALL_W     1600  // 100 us: a tenth of a tick, about one full step at 80 mm/s on a 0.9 degree motor
#define STALL_P    36800  // 2.3 ms
#define STALL_LEAD   400
#define STALL_SLACK  400
static int stall_addr = -1;
static struct { int active, axis, stepped, caught; avr_cycle_count_t start, next, step_at; uint32_t step_pc; } sp_;
static unsigned long stall_expected[2], stall_caught[2], stall_missed[2], stall_spurious;
static void stall_pin(int axis, int level)
{
    avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('K'), axis ? 7 : 2), level);
}
static void stall_poll(void)
{
    uint8_t *latch = &avr->data[stall_addr];
    if (!sp_.active) {
        if (*latch) { ++stall_spurious; *latch = 0; }
        if (!t_first_step || done) return;
        if (!sp_.next) sp_.next = avr->cycle + STALL_P / 2;
        if (avr->cycle < sp_.next) return;
        sp_.active = 1; sp_.stepped = sp_.caught = 0; sp_.start = avr->cycle;
        stall_pin(sp_.axis, 0);
        return;
    }
    const avr_cycle_count_t t = avr->cycle - sp_.start;
    if (*latch & (1 << sp_.axis)) sp_.caught = 1;
    if (*latch & ~(1 << sp_.axis)) { ++stall_spurious; *latch &= (uint8_t)(1 << sp_.axis); }
    if (t >= STALL_W) stall_pin(sp_.axis, 1);
    if (t < STALL_W + STALL_SLACK) return;
    if (sp_.stepped) {
        ++stall_expected[sp_.axis];
        if (sp_.caught) ++stall_caught[sp_.axis]; else ++stall_missed[sp_.axis];
        if (!sp_.caught && getenv("STALL_DEBUG")) fprintf(stderr, "missed: axis %d pulse at %llu, step at %llu pc %05x\n", sp_.axis, (unsigned long long)sp_.start, (unsigned long long)sp_.step_at, sp_.step_pc);
    }
    *latch = 0;
    sp_.active = 0; sp_.next = sp_.start + STALL_P / 2; sp_.axis ^= 1;
}

static void step_hook(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq; (void)value;
    int axis = (int)(long)param;
    if (!started) return; // port initialisation, not a step
    if (sp_.active && axis == sp_.axis && avr->cycle - sp_.start >= STALL_LEAD && avr->cycle + 16 <= sp_.start + STALL_W)
    { sp_.stepped = 1; sp_.step_at = avr->cycle; sp_.step_pc = avr->pc; }
    if (!t_first_step) t_first_step = avr->cycle;
    if (axis == 3 && depth && fr[depth - 1].vec == VEC_COMPB && !fr[depth - 1].open && fr[depth - 1].xyw) ++e_ahead_of_xy;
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
static void flag_hook(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq;
    if (!value) return;
    if ((long)param == 0) started = 1; else done = 1;
}

static uint16_t get_sp(void) { return avr->data[R_SPL] | (avr->data[R_SPH] << 8); }

static int trace_on;
static void trace(void)
{
    static uint16_t ocr = 0xffff; static uint8_t msk = 0xff;
    uint16_t o = avr->data[0x88] | (avr->data[0x89] << 8);
    uint8_t m = avr->data[0x6F];
    if (o != ocr || m != msk || avr->pc == 17 * 4)
        fprintf(stderr, "T %llu pc %05x OCR1A %04x TIMSK1 %02x TIFR1 %02x\n", (unsigned long long)avr->cycle, avr->pc, o, m, avr->data[0x36]);
    ocr = o; msk = m;
}
// FTS_PCPROF=<vector number>: cycles spent per instruction address while that vector's
// interrupt is the innermost one (written to pcprof.txt)
static int prof_vec = -1;
static unsigned long long prof[0x20000];
static avr_cycle_count_t prof_last; static uint32_t prof_pc;
// interrupts-off stretches inside COMPB (after its first sei): longest, and where they start
static avr_cycle_count_t cli_start; static uint32_t cli_pc; static int cli_on;
static avr_cycle_count_t cli_max; static uint32_t cli_max_pc; static unsigned long cli_over8;
static void track(void)
{
    uint32_t pc = avr->pc;
    {
        int inb = depth && fr[depth - 1].vec == VEC_COMPB && fr[depth - 1].open;
        if (!cli_on && inb && !avr->sreg[S_I]) { cli_on = 1; cli_start = avr->cycle; cli_pc = pc; }
        else if (cli_on && (avr->sreg[S_I] || !inb)) {
            avr_cycle_count_t d = avr->cycle - cli_start; cli_on = 0;
            if (t_first_step) { if (d > cli_max) { cli_max = d; cli_max_pc = cli_pc; } if (d > 128) ++cli_over8; }
        }
    }
    if (trace_on) trace();
    if (prof_vec >= 0) {
        if (depth && fr[depth - 1].vec == prof_vec * 4 && prof_pc < 0x40000) prof[prof_pc / 2] += avr->cycle - prof_last;
        prof_last = avr->cycle; prof_pc = pc;
    }
    if (pc == VEC_COMPA || pc == VEC_COMPB || pc == VEC_COMPC) {
        uint16_t sp = get_sp();
        frame_t *f = &fr[depth++];
        f->vec = pc; f->start = avr->cycle; f->nested = 0; f->sp = sp; f->open = 0;
        f->xyw = pc == VEC_COMPB && (avr->data[0x36] & 0x0A); // TIFR1: OCF1A / OCF1C pending
        f->ret_pc = (((uint32_t)avr->data[sp + 1] << 16) | ((uint32_t)avr->data[sp + 2] << 8) | avr->data[sp + 3]) * 2;
        return;
    }
    while (depth) {
        frame_t *f = &fr[depth - 1];
        if (pc != f->ret_pc || get_sp() != (uint16_t)(f->sp + 3)) break;
        avr_cycle_count_t d = avr->cycle - f->start + 5; // +5: interrupt response before the vector
        if (f->vec == VEC_COMPB && !f->open && t_first_step) {
            ++st_b_off.calls; st_b_off.total += d; if (d > st_b_off.max) st_b_off.max = d;
        }
        --depth;
        if (depth) fr[depth - 1].nested += d;
        else if (t_first_step) { busy_total += d; win_busy += d; }
        if (t_first_step) {
            stat_t *s = f->vec == VEC_COMPA ? &st_a : f->vec == VEC_COMPC ? &st_c : &st_b;
            avr_cycle_count_t own = d - f->nested;
            ++s->calls; s->total += own; if (own > s->max) s->max = own;
        }
    }
    // the tick boundary runs at the start of COMPB with interrupts off: time it on its own
    if (depth && fr[depth - 1].vec == VEC_COMPB && !fr[depth - 1].open && avr->sreg[S_I]) {
        frame_t *f = &fr[depth - 1];
        f->open = 1;
        if (t_first_step) {
            avr_cycle_count_t d = avr->cycle - f->start + 5;
            ++st_b_off.calls; st_b_off.total += d; if (d > st_b_off.max) st_b_off.max = d;
        }
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: simrun fw.elf [trace.csv]\n"); return 2; }
    elf_firmware_t f; memset(&f, 0, sizeof(f));
    if (elf_read_firmware(argv[1], &f)) return 1;
    avr = avr_make_mcu_by_name("atmega2560");
    avr_init(avr);
    avr->frequency = 16000000;
    avr_load_firmware(avr, &f);
    if (argc > 2) out = fopen(argv[2], "w");
    for (long i = 0; i < 4; ++i) {
        avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('C'), i), step_hook, (void *)i);
        avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('L'), i), dir_hook, (void *)i);
    }
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('B'), 0), flag_hook, (void *)0L);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('B'), 1), flag_hook, (void *)1L);

    const avr_cycle_count_t win = 160000; // 10 ms
    avr_cycle_count_t next = 0, limit = 16000000ull * 120, worst = 0, worst_at = 0;
    avr_cycle_count_t busy_at_last = 0, seen_last = 0;
    int profile = getenv("FTS_PROFILE") != 0;
    trace_on = getenv("FTS_TRACE") != 0;
    if (getenv("FTS_PCPROF")) prof_vec = atoi(getenv("FTS_PCPROF"));
    if (getenv("FTS_STALL")) {
        unsigned a = 0;
        if (sscanf(getenv("FTS_STALL"), "%x", &a) == 1) stall_addr = (int)a;
        stall_pin(0, 1); stall_pin(1, 1);
    }
    int st = cpu_Running;
    // a stopped or crashed CPU no longer counts cycles: it would never reach the limit
    while (!done && st != cpu_Done && st != cpu_Crashed && avr->cycle < limit) {
        st = avr_run(avr);
        track();
        if (stall_addr >= 0) stall_poll();
        if (t_last_step != seen_last) { seen_last = t_last_step; busy_at_last = busy_total; }
        if (t_first_step && !next) next = avr->cycle + win;
        if (next && avr->cycle >= next) {
            if (win_busy > worst) { worst = win_busy; worst_at = avr->cycle; }
            if (profile) fprintf(stderr, "%.3f %.1f\n", avr->cycle / 16e6, 100.0 * win_busy / win);
            win_busy = 0; next += win;
        }
    }
    double motion = (double)(t_last_step - t_first_step);
    printf("steps: %lu over %.3f s\n", nsteps, motion / 16e6);
    printf("stepper CPU load: mean %.1f %%, worst 10 ms window %.1f %% (at %.2f s)\n",
           100.0 * busy_at_last / motion, 100.0 * worst / win, worst_at / 16e6);
    printf("TIMER1_COMPA: %lu calls, mean %.1f us, max %.1f us\n", st_a.calls, st_a.total / 16.0 / (st_a.calls ? st_a.calls : 1), st_a.max / 16.0);
    if (st_c.calls)
        printf("TIMER1_COMPC: %lu calls, mean %.1f us, max %.1f us (own time, preemption removed)\n", st_c.calls, st_c.total / 16.0 / st_c.calls, st_c.max / 16.0);
    if (st_b.calls)
        printf("TIMER1_COMPB: %lu calls, mean %.1f us, max %.1f us (own time, preemption removed)\n", st_b.calls, st_b.total / 16.0 / st_b.calls, st_b.max / 16.0);
    if (st_b_off.calls)
        printf("TIMER1_COMPB with interrupts off (tick boundary): mean %.1f us, max %.1f us\n", st_b_off.total / 16.0 / st_b_off.calls, st_b_off.max / 16.0);
    printf("E steps ahead of a waiting X / Y step: %lu\n", e_ahead_of_xy);
    if (cli_max) printf("COMPB interrupts-off stretches after its start: max %.1f us (from pc %05x), %lu over 8 us\n", cli_max / 16.0, cli_max_pc, cli_over8);
    // FTS_DUMP=addr,len: print RAM bytes at the end (addresses from avr-nm, minus 0x800000)
    if (getenv("FTS_DUMP")) {
        unsigned ad = 0, ln = 0;
        sscanf(getenv("FTS_DUMP"), "%x,%u", &ad, &ln);
        printf("RAM %04x:", ad);
        for (unsigned i = 0; i < ln; ++i) printf(" %02x", avr->data[ad + i]);
        printf("\n");
    }
    if (stall_addr >= 0)
        printf("stall pulses of %u us: X caught %lu of %lu, Y caught %lu of %lu (missed %lu, %lu), spurious %lu\n",
               STALL_W / 16, stall_caught[0], stall_expected[0], stall_caught[1], stall_expected[1],
               stall_missed[0], stall_missed[1], stall_spurious);
    if (prof_vec >= 0) {
        FILE *pf = fopen("pcprof.txt", "w");
        for (unsigned i = 0; i < 0x20000; ++i) if (prof[i]) fprintf(pf, "%x %llu\n", i * 2, prof[i]);
        fclose(pf);
    }
    printf("%s\n", done ? "finished" : st == cpu_Done || st == cpu_Crashed ? "CPU STOPPED" : "TIMEOUT");
    if (out) fclose(out);
    return done ? 0 : 1;
}
