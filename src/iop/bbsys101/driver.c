/* The Sys1 RPC service used by the EE during boot. */

#include <kernel.h>
#include <sifrpc.h>
#include <atad.h>
#include <sysclib.h>
#include <sys1.h>
#include "record.h"

#define SYS1_PRIORITY   50
#define SYS1_STACK_SIZE 0x800
#define SCE_ID_SIZE     512

ModuleInfo Module = { "Sys1_driver02", 0x0200 };

int sys1_thread_id;
static u_int sys1_buf[SYS1_BUF_WORDS];
static sceSifQueueData sys1_queue;
static sceSifServeData sys1_server;

static int sys1_load(int argc, char *argv[]);
static int sys1_unload(int argc, char *argv[]);
static int sys1_thread(void);
static void *sys1_dispatch(u_int function, void *buffer, int size);

int start(int argc, char *argv[])
{
	if (argc >= 0)
		return sys1_load(argc, argv);
	else
		return sys1_unload(-argc, argv);
}

static int sys1_load(int argc, char *argv[])
{
	struct ThreadParam param;

	param.attr = TH_C;
	param.entry = (void (*)())sys1_thread;
	param.initPriority = SYS1_PRIORITY;
	param.stackSize = SYS1_STACK_SIZE;
	param.option = 0;
	sys1_thread_id = CreateThread(&param);
	if (sys1_thread_id <= 0)
		goto fail;
	if (StartThread(sys1_thread_id, 0) != 0)
		goto fail;
	return REMOVABLE_RESIDENT_END;

fail:
	if (sys1_thread_id > 0)
		DeleteThread(sys1_thread_id);
	return NO_RESIDENT_END;
}

static int sys1_unload(int argc, char *argv[])
{
	if (TerminateThread(sys1_thread_id) != 0)
		goto fail;
	if (!sceSifRemoveRpc(&sys1_server, &sys1_queue))
		goto fail;
	if (!sceSifRemoveRpcQueue(&sys1_queue))
		goto fail;
	if (DeleteThread(sys1_thread_id) != 0)
		goto fail;
	return NO_RESIDENT_END;

fail:
	return REMOVABLE_RESIDENT_END;
}

static int sys1_thread(void)
{
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&sys1_queue, GetThreadId());
	sceSifRegisterRpc(&sys1_server, SYS1_SERVER, sys1_dispatch, sys1_buf, NULL, NULL, &sys1_queue);
	sceSifRpcLoop(&sys1_queue);
	return 0;
}

static void *sys1_dispatch(u_int function, void *buffer, int size)
{
	u_char id[SCE_ID_SIZE];
	int device;

	switch (function) {
	case SYS1_FN_GET:
		device = *(int *)buffer;
		*(int *)buffer = sceAtaGetSceId(device, id);
		sys1_make_record((u_char *)buffer + sizeof(int),
		    id);    /* NOTE: bug: uses the sector even if the read failed */
		memset(id, 0, sizeof(id));
		break;
	case SYS1_FN_END:
		memset(buffer, 0, sizeof(sys1_buf));
		break;
	}
	return buffer;
}
