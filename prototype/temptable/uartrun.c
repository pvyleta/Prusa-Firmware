// Runs an AVR ELF in simavr until it sleeps with interrupts off and copies its UART0 output to stdout.
#include <stdio.h>
#include <string.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/avr_uart.h>

static void uart_out(struct avr_irq_t *irq, uint32_t value, void *param)
{
    (void)irq; (void)param;
    putchar((int)value);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: uartrun fw.elf\n"); return 2; }
    elf_firmware_t f; memset(&f, 0, sizeof(f));
    if (elf_read_firmware(argv[1], &f)) return 1;
    avr_t *avr = avr_make_mcu_by_name("atmega2560");
    if (!avr) return 1;
    avr_init(avr);
    avr->frequency = 16000000;
    avr->log = LOG_NONE;
    avr_load_firmware(avr, &f);
    uint32_t flags = 0;
    avr_ioctl(avr, AVR_IOCTL_UART_GET_FLAGS('0'), &flags);
    flags &= ~AVR_UART_FLAG_STDIO;
    avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT), uart_out, NULL);
    int state = cpu_Running;
    while (state != cpu_Done && state != cpu_Crashed) state = avr_run(avr);
    fflush(stdout);
    return state == cpu_Done ? 0 : 1;
}
