// simavr runner for small AVR tests: prints what the program writes to GPIOR0 (0x3E), stops at byte 4.
#include <stdio.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/sim_io.h>
static int done;
static void con(struct avr_t *avr, avr_io_addr_t a, uint8_t v, void *p)
{
    (void)avr; (void)a; (void)p;
    if (v == 4) done = 1; else putchar(v);
}
int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    elf_firmware_t f = {0};
    if (elf_read_firmware(argv[1], &f)) return 2;
    avr_t *avr = avr_make_mcu_by_name("atmega2560");
    avr_init(avr); avr->log = 0; avr->frequency = 16000000;
    avr_load_firmware(avr, &f);
    avr_register_io_write(avr, 0x3E, con, NULL);
    int st = cpu_Running;
    while (!done && st != cpu_Done && st != cpu_Crashed) st = avr_run(avr);
    return done ? 0 : 1;
}
