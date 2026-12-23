//bootapp.c
#include "bootapp.h"
#include <avr/pgmspace.h>

#include <stdio.h>

void bootapp_print_vars(void)
{
	printf_P(PSTR("boot_src_addr  =0x%08lx\n"), boot_src_addr);
	printf_P(PSTR("boot_dst_addr  =0x%08lx\n"), boot_dst_addr);
	printf_P(PSTR("boot_copy_size =0x%04x\n"), boot_copy_size);
	printf_P(PSTR("boot_reserved  =0x%02x\n"), boot_reserved);
	printf_P(PSTR("boot_app_flags =0x%02x\n"), boot_app_flags);
	printf_P(PSTR("boot_app_magic =0x%08lx\n"), boot_app_magic);
}
