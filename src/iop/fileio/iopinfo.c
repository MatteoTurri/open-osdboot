/*
 * FILEIO: the information server, which tells the EE the size of the IOP's
 * memory. Nothing starts it.
 */

#include <kernel.h>
#include <sifrpc.h>
#include <stdio.h>
#include "fileio.h"

#define INFO_SERVER     0x80000007

/* requests */
#define INFO_MEMSIZE    1

/* BOOT_MODE_MACHINE gives the size of the IOP's memory, in KB, in its value, whose two low bits are
   not part of it */
#define DEFAULT_MEMSIZE     0x800   /* 2 MB */

static int rdata[4];
static u_int rpc_buf[16];
static sceSifQueueData qd;
static sceSifServeData sd;

static void get_memsize(void *data, int size, int *ret)
{
	bootmode_t *mode;

	mode = QueryBootMode(BOOT_MODE_MACHINE);
	if (mode == NULL) {
		*ret = DEFAULT_MEMSIZE;
	} else {
		*ret = mode->value & ~3;
	}
}

static void *iopinfo_rpc(u_int fno, void *data, int size)
{
	switch (fno) {
	case INFO_MEMSIZE:
		get_memsize(data, size, rdata);
		break;
	default:
		printf("sce_iopinfo: unrecognized code %x\n", fno);
		break;
	}
	return rdata;
}

int iopinfo_main(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	printf("iop infomation service (00/02/29)\n");
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&qd, GetThreadId());
	sceSifRegisterRpc(&sd, INFO_SERVER, iopinfo_rpc, rpc_buf, NULL, NULL, &qd);
	sceSifRpcLoop(&qd);
	return 0;
}
