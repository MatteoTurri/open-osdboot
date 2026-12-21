/*
 * The CP0 Status register: interrupt enables and the operating mode.
 */

#include <eekernel.h>
#include "cpu.h"

int cpu_get_status(void)
{
	int sr;

	__asm__ volatile("mfc0 %0, $12" : "=r"(sr));
	return sr;
}

/* Sets the Status register with interrupts disabled first, and returns it
   as read back. */
int cpu_set_status(int sr)
{
	DIntr();
	__asm__ volatile("mtc0 %0, $12; sync.p" : : "r"(sr));
	__asm__ volatile("mfc0 %0, $12; sync.p" : "=r"(sr));
	return sr;
}
