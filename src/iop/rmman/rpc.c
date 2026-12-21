/* RMMAN: the SIF RPC server through which the EE calls the library. */

#include <kernel.h>
#include <sif.h>
#include <sifrpc.h>
#include <stdio.h>
#include "rmman.h"

static struct {
	int thid;
	sceSifQueueData qd;
	sceSifServeData sd;
	struct rm_rpc_packet packet;
} rpc;

static struct rm_rpc_packet *rpc_init(struct rm_rpc_packet *p)
{
	p->result = rmmanInit();
	return p;
}

static struct rm_rpc_packet *rpc_end(struct rm_rpc_packet *p)
{
	p->result = rmmanEnd();
	return p;
}

static struct rm_rpc_packet *rpc_version(struct rm_rpc_packet *p)
{
	p->result = rm_version();
	return p;
}

static struct rm_rpc_packet *rpc_open(struct rm_rpc_packet *p)
{
	p->result = rmmanOpen(p->port, p->slot, p->addr, &p->stat);
	return p;
}

static struct rm_rpc_packet *rpc_close(struct rm_rpc_packet *p)
{
	p->result = rmmanClose(p->port, p->slot);
	return p;
}

static void *rpc_func(u_int fno, void *buff, int size)
{
	struct rm_rpc_packet *p = buff;

	switch (p->command) {
	case RMMAN_RPCFUNC_INIT:
		rpc_init(p);
		break;
	case RMMAN_RPCFUNC_END:
		rpc_end(p);
		break;
	case RMMAN_RPCFUNC_OPEN:
		rpc_open(p);
		break;
	case RMMAN_RPCFUNC_CLOSE:
		rpc_close(p);
		break;
	case RMMAN_RPCFUNC_VERSION:
		rpc_version(p);
		break;
	default:
		printf("invalid function code (%03x)\n", ((struct rm_rpc_packet *)buff)->command);
		break;
	}
	return buff;
}

static void rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		printf("yet sif hasn't been init\n");
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&rpc.qd, GetThreadId());
	sceSifRegisterRpc(&rpc.sd, RMMAN_RPC_ID, rpc_func, &rpc.packet, NULL, NULL, &rpc.qd);
	sceSifRpcLoop(&rpc.qd);
}

int rm_rpc_start(void)
{
	struct ThreadParam param;

	param.attr = TH_C;
	param.entry = rpc_thread;
	param.initPriority = RM_THREAD_PRIO;
	param.stackSize = RM_STACK_SIZE;
	if ((rpc.thid = CreateThread(&param)) == 0) {    /* NOTE: bug: negative IDs pass this check */
		return 0;
	}
	StartThread(rpc.thid, 0);
	return 1;
}
