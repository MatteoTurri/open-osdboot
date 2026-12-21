/*
 * The kernel supplies the index into the SBIOS call table. Empty slots return -1.
 */
#include "sbios.h"

#define SBIOS_VERSION	0x0257

typedef int (*sbios_handler)(void *);
extern sbios_handler sbios_table[];

int sbios(int func, void *arg)
{
	sbios_handler handler = sbios_table[func];

	if (handler)
		return handler(arg);
	return -1;
}

int sbcall_getver(void *arg)
{
	return SBIOS_VERSION;
}
