// Runs the bed PWM harness in simavr; prints every change of the heater pin as "<cycle> <level>"
// and the cycle at which the harness reports the end (PB0).
#include <stdio.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/avr_ioport.h>
static avr_t *avr; static int done;
static void pin(struct avr_irq_t *irq, uint32_t v, void *p) { (void)irq; (void)p; printf("%llu %u\n", (unsigned long long)avr->cycle, v); }
static void fin(struct avr_irq_t *irq, uint32_t v, void *p) { (void)irq; (void)p; if (v) done = 1; }
int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    elf_firmware_t f; memset(&f, 0, sizeof(f));
    if (elf_read_firmware(argv[1], &f)) return 1;
    avr = avr_make_mcu_by_name("atmega2560");
    avr_init(avr); avr->frequency = 16000000; avr->log = LOG_NONE;
    avr_load_firmware(avr, &f);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('G'), 5), pin, 0);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('B'), 0), fin, 0);
    while (!done && avr->cycle < 400000000ULL) { int s = avr_run(avr); if (s == cpu_Done || s == cpu_Crashed) return 1; }
    printf("END %llu\n", (unsigned long long)avr->cycle);
    return done ? 0 : 1;
}
