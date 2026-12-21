/* The IOP heap: memory on the IOP, allocated and freed through its RPC
 * server, and the SBIOS calls 64 to 66 on it. Each call returns once its
 * request is sent; the result comes to the caller's end function. */

#include "sifrpc.h"

#define HEAP_SERVER     0x80000003

#define HEAP_ALLOC      1
#define HEAP_FREE       2

struct sbr_ioph_alloc_arg {
	int size;
};

struct sbr_ioph_free_arg {
	void *addr;
};

static int _bind = -1;
static sceSifClientData heap_cd;
/* Each one-word transfer has a cache line of its own. */
static u_int heap_rbuf[EE_CACHE_LINE / sizeof(u_int)] __attribute__((aligned(EE_CACHE_LINE)));
static u_int alloc_sdata[EE_CACHE_LINE / sizeof(u_int)] __attribute__((aligned(EE_CACHE_LINE)));
static u_int free_sdata[EE_CACHE_LINE / sizeof(u_int)] __attribute__((aligned(EE_CACHE_LINE)));

/* The server may not be registered yet: the kernel asks again until bound. */
static void _iophinit_end(void *p)
{
	struct sbr_common_arg *arg = p;

	if (heap_cd.serve != 0) {
		arg->result = 0;
		_bind = 0;
	} else {
		arg->result = -1;
	}
	arg->func(arg->para, arg->result);
}

int sbcall_iophinit(void *p)
{
	struct sbr_common_arg *arg = p;

	if (_bind >= 0) {
		return -1;
	}
	return sceSifBindRpc(&heap_cd, HEAP_SERVER, SIF_RPCM_NOWAIT, _iophinit_end, arg);
}

static void _iophalloc_end(void *p)
{
	struct sbr_common_arg *arg = p;

	arg->result = heap_rbuf[0];
	arg->func(arg->para, arg->result);
}

int sbcall_iophalloc(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_ioph_alloc_arg *a = arg->arg;

	if (_bind < 0) {
		return -1;
	}
	alloc_sdata[0] = a->size;
	return sceSifCallRpc(&heap_cd, HEAP_ALLOC, SIF_RPCM_NOWAIT, alloc_sdata, sizeof(alloc_sdata[0]), heap_rbuf,
	    sizeof(heap_rbuf[0]), _iophalloc_end, arg);
}

static void _iophfree_end(void *p)
{
	struct sbr_common_arg *arg = p;

	arg->result = heap_rbuf[0];
	arg->func(arg->para, arg->result);
}

int sbcall_iophfree(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_ioph_free_arg *a = arg->arg;

	if (_bind < 0) {
		return -1;
	}
	free_sdata[0] = (u_int)a->addr;
	return sceSifCallRpc(&heap_cd, HEAP_FREE, SIF_RPCM_NOWAIT, free_sdata, sizeof(free_sdata[0]), heap_rbuf,
	    sizeof(heap_rbuf[0]), _iophfree_end, arg);
}
