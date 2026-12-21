/*
 * FILEIO: the heap server, through which the EE allocates and frees blocks of
 * the IOP's memory and loads files into them.
 */

#include <kernel.h>
#include <sysmem.h>
#include <ioman.h>
#include <sifrpc.h>
#include <stdio.h>
#include "fileio.h"

#define HEAP_SERVER     0x80000003

/* requests */
#define HEAP_ALLOC      1
#define HEAP_FREE       2
#define HEAP_LOAD       3
#define HEAP_SYSMEM     4

#define HEAP_PATHMAX    252

typedef struct {
	void *addr;
	char name[HEAP_PATHMAX];
} heap_load_pkt;

typedef struct {
	u_int size;
	int mode;
	void *addr;
} heap_sysmem_pkt;

static int rdata[4];
static sceSifQueueData qd;
static sceSifServeData sd;
static u_int rpc_buf[sizeof(heap_load_pkt) / sizeof(u_int)];

/* Reads a whole file into a block of memory the EE has allocated. */
static void load_heap(heap_load_pkt *pkt, int size, int *ret)
{
	int fd;
	int fsize;
	int r;

	fd = open(pkt->name, O_RDONLY);
	if (fd < 0) {
		printf("load heap :error \n");
		r = -1;
	} else {
		fsize = lseek(fd, 0, SEEK_END); /* NOTE: bug: a seek error becomes the read size */
		lseek(fd, 0, SEEK_SET);
		r = (fsize == read(fd, pkt->addr, fsize)) ? 0 : -2;
		close(fd);
	}
	*ret = r;
}

static void alloc_heap(u_int *data, int size, int *ret)
{
	int state;
	void *p;

	CpuSuspendIntr(&state);
	p = AllocSysMemory(ALLOC_FIRST, data[0], NULL);
	CpuResumeIntr(state);
	*ret = (int)p;
}

static void alloc_sysmem(heap_sysmem_pkt *pkt, int size, int *ret)
{
	int state;
	void *p;

	CpuSuspendIntr(&state);
	p = AllocSysMemory(pkt->mode, pkt->size, pkt->addr);
	CpuResumeIntr(state);
	*ret = (int)p;
}

static void free_heap(u_int *data, int size, int *ret)
{
	int state;

	CpuSuspendIntr(&state);
	*ret = FreeSysMemory((void *)data[0]);
	CpuResumeIntr(state);
}

static void *heap_rpc(u_int fno, void *data, int size)
{
	switch (fno) {
	case HEAP_LOAD:
		load_heap(data, size, rdata);
		break;
	case HEAP_ALLOC:
		alloc_heap(data, size, rdata);
		break;
	case HEAP_FREE:
		free_heap(data, size, rdata);
		break;
	case HEAP_SYSMEM:
		alloc_sysmem(data, size, rdata);
		break;
	default:
		printf("sce_iopmem: unrecognized code %x\n", fno);
		break;
	}
	return rdata;
}

int iopheap_main(void)
{
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	printf("iop heap service (99/11/03)\n");
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&qd, GetThreadId());
	sceSifRegisterRpc(&sd, HEAP_SERVER, heap_rpc, rpc_buf, NULL, NULL, &qd);
	sceSifRpcLoop(&qd);
	return 0;
}
