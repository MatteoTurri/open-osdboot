/*
 * FILEIO: the IOP's file services for the EE. start() runs the file server
 * and the heap server, each in a thread of its own.
 */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include "fileio.h"

/* the stacks of the server threads */
#define FILEIO_STACK        0x1000
#define IOPHEAP_STACK       0x800

ModuleInfo Module = { "FILEIO_service", 0x020b };

int start(int argc, char *argv[])
{
	struct ThreadParam param;
	bootmode_t *mode;
	int thid;

	FlushDcache();
	mode = QueryBootMode(BOOT_MODE_ILOADP);
	if (mode != NULL) {
		if (mode->data[0] & ILOADP_SIF_INIT) {
			printf(" No SIF service(fileio)\n");
			return NO_RESIDENT_END;
		}
		if (mode->data[0] & ILOADP_NO_FILEIO) {
			printf(" No FILEIO service\n");
			return NO_RESIDENT_END;
		}
	}
	CpuEnableIntr();
	param.attr = TH_C;
	param.entry = (void (*)())fileio_main;
	param.initPriority = FILEIO_PRIO;
	param.stackSize = FILEIO_STACK;
	param.option = 0;
	thid = CreateThread(&param);
	if (thid > 0) {
		StartThread(thid, 0);
	} else {
		return NO_RESIDENT_END;
	}
	param.attr = TH_C;
	param.entry = (void (*)())iopheap_main;
	param.initPriority = FILEIO_PRIO;
	param.stackSize = IOPHEAP_STACK;
	param.option = 0;
	thid = CreateThread(&param);
	if (thid > 0) {
		StartThread(thid, 0);
	} else {
		return NO_RESIDENT_END; /* NOTE: bug: the file server can still be running when FILEIO is unloaded */
	}
	return RESIDENT_END;
}
