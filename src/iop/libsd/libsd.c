/*
 * LIBSD: the SDK's low-level sound library. It drives the two cores of the
 * SPU2: their registers, the transfers to and from sound memory by DMA or by
 * the CPU, the effect area, and the interrupts of the end of a transfer and of
 * the IRQ address.
 */

#include <kernel.h>
#include "sdpriv.h"

ModuleInfo Module = { "Sound_Device_Library", 0x0104 };

extern struct _iop_library _exp_libsd;

int start(int argc, char *argv[])
{
	int state;
	int ret;

	CpuSuspendIntr(&state);
	ret = RegisterLibraryEntries(&_exp_libsd);
	CpuResumeIntr(state);
	if (ret != 0)
		return NO_RESIDENT_END;
	InitSpu2();
	InitLibState();
	return RESIDENT_END;
}
