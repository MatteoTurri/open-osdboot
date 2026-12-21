/*
 * EESYNC: a module that does nothing and does not stay resident, which takes
 * the place of the one that tells the EE the IOP has booted.
 */

#include <kernel.h>

ModuleInfo Module = { "dummy_module", 0x0301 };

int start(int argc, char *argv[])
{
	return NO_RESIDENT_END;
}
