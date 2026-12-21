/* RMMAN2: the SIF RPC server through which the EE calls the library. */

#include <kernel.h>
#include <sif.h>
#include <sifrpc.h>
#include "rmman2.h"

static struct {
	int thid;
	sceSifQueueData qd;
	sceSifServeData sd;
	struct rm2_rpc_packet packet;
} rpc;

static struct rm2_rpc_packet *rpc_init(struct rm2_rpc_packet *p)
{
	p->result = rmmanInit();
	return p;
}

static struct rm2_rpc_packet *rpc_end(struct rm2_rpc_packet *p)
{
	p->result = rmmanEnd();
	return p;
}

static struct rm2_rpc_packet *rpc_open(struct rm2_rpc_packet *p)
{
	p->result = rmmanOpen(p->u.addr, &p->stat);
	return p;
}

static struct rm2_rpc_packet *rpc_close(struct rm2_rpc_packet *p)
{
	p->result = rmmanClose();
	return p;
}

static struct rm2_rpc_packet *rpc_version(struct rm2_rpc_packet *p)
{
	p->result = rm_version();
	return p;
}

static struct rm2_rpc_packet *rpc_irfeature(struct rm2_rpc_packet *p)
{
	p->result = rm_get_irfeature(&p->u.feature);
	return p;
}

static struct rm2_rpc_packet *rpc_ignore(struct rm2_rpc_packet *p)
{
	p->result = rm_ignore(p->u.mode);
	return p;
}

static void *rpc_func(u_int fno, void *buff, int size)
{
	struct rm2_rpc_packet *p = buff;

	switch (p->command) {
	case RMMAN2_RPCFUNC_INIT:
		rpc_init(p);
		break;
	case RMMAN2_RPCFUNC_END:
		rpc_end(p);
		break;
	case RMMAN2_RPCFUNC_OPEN:
		rpc_open(p);
		break;
	case RMMAN2_RPCFUNC_CLOSE:
		rpc_close(p);
		break;
	case RMMAN2_RPCFUNC_VERSION:
		rpc_version(p);
		break;
	case RMMAN2_RPCFUNC_IRFEATURE:
		rpc_irfeature(p);
		break;
	case RMMAN2_RPCFUNC_IGNORE:
		rpc_ignore(p);
		break;
	}
	return buff;
}

static void rpc_thread(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&rpc.qd, GetThreadId());
	sceSifRegisterRpc(&rpc.sd, RMMAN2_RPC_ID, rpc_func, &rpc.packet, NULL, NULL, &rpc.qd);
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
