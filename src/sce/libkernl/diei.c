/* libkernl 2340: DI and EI. Both return whether interrupts were enabled before. */

#include <eekernel.h>
#include <eeregs.h>
#include "libkernl_internal.h"

int DIntr(void)
{
	int eie, stat;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		/* di may not take effect at once: repeat until EIE reads clear */
		do {
			__asm__ volatile("di");
			__asm__ volatile("sync.p");
			READ_STATUS(stat);
		} while (stat & STATUS_EIE);
	}
	return eie != 0;
}

int EIntr(void)
{
	int eie;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	__asm__ volatile("ei");
	return eie != 0;
}
