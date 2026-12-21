/* libkernl 2340: IOP memory, allocated and filled through the heap RPC server. */

#include <eekernel.h>
#include <sifrpc.h>
#include "libkernl_internal.h"

#define HEAP_SERVER     0x80000003

#define HEAP_ALLOC      1
#define HEAP_FREE       2
#define HEAP_LOAD       3
#define HEAP_SYSMEM     4

#define HEAP_PATHMAX    252
#define HEAP_BUF_WORDS  16

typedef struct {
	u_int size;
	int type;
	void *addr;
} heap_sysmem_pkt;

typedef union {
	u_int size;
	void *addr;
	heap_sysmem_pkt sysmem;
	u_int words[HEAP_BUF_WORDS]; /* unused, but part of the layout */
} heap_request;

typedef struct {
	void *addr;
	char name[HEAP_PATHMAX];
} heap_load_pkt;

static int _bind = -1;
static sceSifClientData heap_cd __attribute__((aligned(64)));
static u_int heap_rbuf[HEAP_BUF_WORDS] __attribute__((aligned(64)));
static heap_request sdata __attribute__((aligned(64)));
static heap_load_pkt _lih_data __attribute__((aligned(64)));

#define HEAP_CALL(fno, pkt, len) sceSifCallRpc(&heap_cd, (fno), 0, (pkt), (len), heap_rbuf, sizeof(heap_rbuf[0]), 0, 0)

int sceSifInitIopHeap(void)
{
	int delay;

	while (1) {
		if (sceSifBindRpc(&heap_cd, HEAP_SERVER, 0) < 0) {
			return -1;
		}
		if (heap_cd.serve != 0) {
			_bind = 0;
			break;
		}
		delay = SIF_RETRY_DELAY;
		while (delay--)
			;
	}
	return 0;
}

void *sceSifAllocIopHeap(u_int size)
{
	if (_bind < 0) {
		return 0;
	}
	sdata.size = size;
	if (HEAP_CALL(HEAP_ALLOC, &sdata, sizeof(sdata.size)) < 0) {
		return 0;
	}
	return (void *)heap_rbuf[0];
}

void *sceSifAllocSysMemory(int type, u_int size, void *addr)
{
	if (_bind < 0) {
		return 0;
	}
	sdata.sysmem.size = size;
	sdata.sysmem.type = type;
	sdata.sysmem.addr = addr;
	if (HEAP_CALL(HEAP_SYSMEM, &sdata, sizeof(sdata.sysmem)) < 0) {
		return 0;
	}
	return (void *)heap_rbuf[0];
}

int sceSifFreeIopHeap(void *addr)
{
	if (_bind < 0) {
		return 0;
	}
	sdata.addr = addr;
	if (HEAP_CALL(HEAP_FREE, &sdata, sizeof(sdata.addr)) < 0) {
		return -1;
	}
	return heap_rbuf[0];
}

int sceSifFreeSysMemory(void *addr)
{
	return sceSifFreeIopHeap(addr);
}

/* Loads the entire file into a block the caller has already allocated on the IOP. */
int sceSifLoadIopHeap(const char *name, void *addr)
{
	int i;

	if (_bind < 0) {
		return 0;
	}
	for (i = 0; i < HEAP_PATHMAX; i++) {
		if ((_lih_data.name[i] = name[i]) == 0) {
			break;
		}
	}
	if (i == HEAP_PATHMAX) {
		_lih_data.name[HEAP_PATHMAX - 1] = 0; /* redundant as written */
		i = HEAP_PATHMAX - 1;
	}
	_lih_data.addr = addr;
	_lih_data.name[HEAP_PATHMAX - 1] = 0;
	if (HEAP_CALL(HEAP_LOAD, &_lih_data, sizeof(_lih_data.addr) + i + 1) < 0) {
		return -1;
	}
	return heap_rbuf[0];
}
