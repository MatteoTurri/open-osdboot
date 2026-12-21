/*
 * MCSERV: the SIF RPC server through which the EE's memory card library
 * calls mcman. Reads and directory entries go back to the EE by DMA, writes
 * and file information are fetched from it.
 */

#include <kernel.h>
#include <stdio.h>
#include <sysclib.h>
#include <kerror.h>
#include <sif.h>
#include <sifrpc.h>
#include <mcman.h>

static char __ps2_libinfo__[16] = "PsIImcserv  2320"; /* unused, but part of the layout */

ModuleInfo Module = { "mcserv", 0x020e };

extern struct _iop_library _exp_mcserv;

#define MCSERV_RPC_ID       0x80000400

/* the RPC functions */
#define MC_RPC_GET_INFO     0x01
#define MC_RPC_OPEN         0x02
#define MC_RPC_CLOSE        0x03
#define MC_RPC_SEEK         0x04
#define MC_RPC_READ         0x05
#define MC_RPC_WRITE        0x06
#define MC_RPC_FLUSH        0x0a
#define MC_RPC_CHDIR        0x0c
#define MC_RPC_GET_DIR      0x0d
#define MC_RPC_SET_INFO     0x0e
#define MC_RPC_DELETE       0x0f
#define MC_RPC_FORMAT       0x10
#define MC_RPC_UNFORMAT     0x11
#define MC_RPC_GET_ENT      0x12
#define MC_RPC_CHANGE_PRIO  0x14
#define MC_RPC_GET_SLOT_MAX 0x15
#define MC_RPC_CHECK_BLOCK  0x33
#define MC_RPC_INIT         0xfe

#define MCSERV_THREAD_PRIO  104
#define MCSERV_STACK_SIZE   0x1000

/* temporary priority of the caller changing the server thread priority */
#define MCSERV_CHANGE_PRIO  8

#define MC_DMA_ALIGN 16
#define MC_EE_CACHE_LINE    64
#define MC_EE_LINE_MASK     (MC_EE_CACHE_LINE - 1)
#define MC_DMA_POLL_USEC    100
#define MCSERV_BUFSIZE      8192

/* sceMcGetInfo: the free space could not be read */
#define MC_RES_NO_FREE      -11

/* the request of the calls on open files and on whole cards */
struct mc_ord_param {
	int fd;
	int port;
	int slot;
	int size;                   /* GET_INFO: the format is wanted */
	int offset;                 /* GET_INFO: the free space is wanted; CHECK_BLOCK: the block */
	int origin;                 /* GET_INFO: the type is wanted; WRITE: the bytes in data; CHANGE_PRIO */
	u_char *buffer;             /* the EE's data */
	struct mc_next_param *param;                /* the EE's struct mc_next_param */
	u_char data[MC_DMA_ALIGN];            /* WRITE: a short write or the unaligned head */
};

/* the request of the calls taking a path */
struct mc_fname_param {
	int port;
	int slot;
	int flags;
	int maxent;
	sceMcTblGetDir *table;      /* the EE's table; CHDIR: its buffer for the current directory */
	u_char name[MC_PATH_SIZE];
};

/* what the server sends back to the EE besides the result: the ends of a read sent separately from
   whole lines, or the information of the card */
struct mc_next_param {
	int size1;                  /* GET_INFO: the card type */
	int size2;                  /* GET_INFO: the free space */
	u_char *dest1;
	u_char *dest2;
	u_char buf1[MC_EE_CACHE_LINE];
	u_char buf2[MC_EE_CACHE_LINE];
	int format;                 /* GET_INFO: the card is formatted */
	int pad[11];                /* unused, but part of the layout */
};

/* the reply of every call */
struct mc_rpc_stat {
	int result;
	int mcserv_version;         /* INIT */
	int mcman_version;          /* INIT */
};

static struct mc_rpc_stat rpc_stat;
static u_char mcserv_buf[MCSERV_BUFSIZE];      /* the data on its way between the EE and mcman */
static u_int mcserv_rpc_buf[266];               /* the request, struct mc_ord_param or mc_fname_param */
static int mcserv_tidS_0400;
static sceSifQueueData mcserv_qdS_0400;
static sceSifServeData mcserv_sdS_0400;
static int mcserv_in_rpc_0400;

static int mcserv_stop(int argc, char *argv[]);
static void thread_rpc_S_0400(void);
static void *cb_rpc_S_0400(u_int fno, void *buf, int size);
static int _McInit(void *buf);
static int _McChangeThreadPriority(void *buf);
static int _McGetSlotMax(void *buf);
static int _McOpen(void *buf);
static int _McClose(void *buf);
static int _McSeek(void *buf);
static int _McRead(void *buf);
static int _McWrite(void *buf);
static int _McGetDir(void *buf);
static int _McChDir(void *buf);
static int _McFormat(void *buf);
static int _McUnformat(void *buf);
static int _McGetInfo(void *buf);
static int _McGetEntSpace(void *buf);
static int _McDelete(void *buf);
static int _McFlush(void *buf);
static int _McSetFileInfo(void *buf);
static int _McCheckBlock(void *buf);

int start(int argc, char *argv[])
{
	struct ThreadParam param;
	int i;
	int thpri;

	if (argc < 0) {
		return mcserv_stop(-argc, argv);
	}
	if (RegisterLibraryEntries(&_exp_mcserv) != 0) {
		return NO_RESIDENT_END;
	}
	CpuEnableIntr();
	thpri = MCSERV_THREAD_PRIO;
	for (i = 0; i < argc; i++) {
		if (strncmp("thpri=", argv[i], 6) == 0) {
			thpri = strtol(argv[i] + 6, NULL, 10);
			if (thpri < USER_HIGHEST_PRIORITY || thpri > USER_LOWEST_PRIORITY) {
				printf("mcserv.irx: thread prority definition ignored.\n");
				thpri = MCSERV_THREAD_PRIO;
			}
		}
	}
	param.initPriority = thpri;
	param.attr = TH_C;
	param.stackSize = MCSERV_STACK_SIZE;
	param.option = 0;
	param.entry = thread_rpc_S_0400;
	mcserv_tidS_0400 = CreateThread(&param); /* NOTE: bug: starts the thread even if creation fails. */
	StartThread(mcserv_tidS_0400, 0);
	return REMOVABLE_RESIDENT_END;
}

/* Unloads the module, unless a call is being served. */
static int mcserv_stop(int argc, char *argv[])
{
	int oldstat;
	int ret;

	if (mcserv_in_rpc_0400) {
		return REMOVABLE_RESIDENT_END;
	}
	CpuSuspendIntr(&oldstat);
	ret = ReleaseLibraryEntries(&_exp_mcserv);
	CpuResumeIntr(oldstat);
	if (ret == 0 || ret == KE_LIBRARY_NOTFOUND) {
		TerminateThread(mcserv_tidS_0400);
		DeleteThread(mcserv_tidS_0400);
		sceSifRemoveRpc(&mcserv_sdS_0400, &mcserv_qdS_0400);
		sceSifRemoveRpcQueue(&mcserv_qdS_0400);
		return NO_RESIDENT_END;
	}
	return REMOVABLE_RESIDENT_END;
}

/* Gives the server thread another priority, for the modules of the IOP. */
int McServChangeThreadPriority(int prio)
{
	struct ThreadInfo info;
	int ret;

	if (prio < USER_HIGHEST_PRIORITY || prio > USER_LOWEST_PRIORITY) {
		return KE_ILLEGAL_PRIORITY;
	}
	ReferThreadStatus(TH_SELF, &info); /* NOTE: bug: uses info even on failure. */
	ChangeThreadPriority(TH_SELF, MCSERV_CHANGE_PRIO);
	if (mcserv_tidS_0400 > 0) {
		ret = ChangeThreadPriority(mcserv_tidS_0400, prio);
		if (ret < 0) {
			return ret; /* NOTE: bug: the caller keeps the temporary priority */
		}
	}
	ChangeThreadPriority(TH_SELF, info.currentPriority);
	return 0;
}

static void thread_rpc_S_0400(void)
{
	WaitSema(McGetIoSema());     /* NOTE: bug: taken once here, given back at the end of every call */
	if (!sceSifCheckInit()) {
		sceSifInit();
	}
	sceSifInitRpc(0);
	sceSifSetRpcQueue(&mcserv_qdS_0400, GetThreadId());
	sceSifRegisterRpc(&mcserv_sdS_0400, MCSERV_RPC_ID, cb_rpc_S_0400, mcserv_rpc_buf, NULL, NULL, &mcserv_qdS_0400);
	sceSifRpcLoop(&mcserv_qdS_0400);
}

static void *cb_rpc_S_0400(u_int fno, void *buf, int size)
{
	mcserv_in_rpc_0400 = 1;
	switch (fno) { /* NOTE: bug: unknown calls keep the previous result. */
	case MC_RPC_INIT:
		rpc_stat.result = _McInit(mcserv_rpc_buf);
		rpc_stat.mcserv_version = Module.version;
		rpc_stat.mcman_version = McGetModuleInfo()->version;
		break;
	case MC_RPC_OPEN:
		rpc_stat.result = _McOpen(mcserv_rpc_buf);
		break;
	case MC_RPC_CLOSE:
		rpc_stat.result = _McClose(mcserv_rpc_buf);
		break;
	case MC_RPC_READ:
		rpc_stat.result = _McRead(mcserv_rpc_buf);
		break;
	case MC_RPC_WRITE:
		rpc_stat.result = _McWrite(mcserv_rpc_buf);
		break;
	case MC_RPC_SEEK:
		rpc_stat.result = _McSeek(mcserv_rpc_buf);
		break;
	case MC_RPC_GET_DIR:
		rpc_stat.result = _McGetDir(mcserv_rpc_buf);
		break;
	case MC_RPC_FORMAT:
		rpc_stat.result = _McFormat(mcserv_rpc_buf);
		break;
	case MC_RPC_UNFORMAT:
		rpc_stat.result = _McUnformat(mcserv_rpc_buf);
		break;
	case MC_RPC_GET_INFO:
		rpc_stat.result = _McGetInfo(mcserv_rpc_buf);
		break;
	case MC_RPC_DELETE:
		rpc_stat.result = _McDelete(mcserv_rpc_buf);
		break;
	case MC_RPC_FLUSH:
		rpc_stat.result = _McFlush(mcserv_rpc_buf);
		break;
	case MC_RPC_CHDIR:
		rpc_stat.result = _McChDir(mcserv_rpc_buf);
		break;
	case MC_RPC_SET_INFO:
		rpc_stat.result = _McSetFileInfo(mcserv_rpc_buf);
		break;
	case MC_RPC_GET_ENT:
		rpc_stat.result = _McGetEntSpace(mcserv_rpc_buf);
		break;
	case MC_RPC_CHECK_BLOCK:
		rpc_stat.result = _McCheckBlock(mcserv_rpc_buf);
		break;
	case MC_RPC_CHANGE_PRIO:
		rpc_stat.result = _McChangeThreadPriority(mcserv_rpc_buf);
		break;
	case MC_RPC_GET_SLOT_MAX:
		rpc_stat.result = _McGetSlotMax(mcserv_rpc_buf);
		break;
	}
	McReplaceBadBlock(); /* NOTE: bug: ignores replacement errors. */
	SignalSema(McGetIoSema());
	mcserv_in_rpc_0400 = 0;
	return &rpc_stat;
}

static int _McInit(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McRetOnly(dp->fd);
}

/* Changes the priority of the server thread, which serves this call. */
static int _McChangeThreadPriority(void *buf)
{
	struct mc_ord_param *dp = buf;
	int prio = dp->origin;

	if (prio < USER_HIGHEST_PRIORITY || prio > USER_LOWEST_PRIORITY) {
		return KE_ILLEGAL_PRIORITY;
	}
	ChangeThreadPriority(TH_SELF, prio);
	return 0;
}

static int _McGetSlotMax(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McGetSlotMax(dp->port);
}

static int _McOpen(void *buf)
{
	struct mc_fname_param *np = buf;

	return McOpen(np->port, np->slot, np->name, np->flags);
}

static int _McClose(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McClose(dp->fd);
}

static int _McSeek(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McSeek(dp->fd, dp->offset, dp->origin);
}

static inline void mcserv_wait_dma(u_int id)
{
	while (sceSifDmaStat(id) >= 0) {
		DelayThread(MC_DMA_POLL_USEC);
	}
}

/*
 * Reads into the EE's buffer. The DMA moves whole 64-byte lines, so the
 * parts before the first boundary and after the last one go to the EE in
 * the struct mc_next_param, for its library to copy.
 */
static int _McRead(void *buf)
{
	struct mc_ord_param *dp = buf;
	int total;
	int left;
	int ret;
	int size;
	u_char *eedata;
	struct mc_next_param next;
	sceSifDmaData sdd;
	int oldstat;
	u_int id;

	eedata = dp->buffer;
	total = 0;
	next.dest1 = NULL;
	next.dest2 = NULL;
	next.size2 = 0;
	next.size1 = 0;
	ret = 0;
	left = dp->size;
	if (left <= MC_EE_CACHE_LINE) {
		next.size1 = left;
	} else {
		/* up to the first line boundary: the line that holds the byte before the buffer, less
           the buffer one line lower */
		u_int line = ((u_int)eedata - 1) & ~MC_EE_LINE_MASK;
		u_int base = (u_int)eedata - MC_EE_CACHE_LINE;
		next.size1 = line - base;
	}
	left -= next.size1;
	next.size2 = left & MC_EE_LINE_MASK;
	left -= next.size2;
	if (next.size2 != 0) {
		next.dest2 = eedata + next.size1 + left;
	}
	if (next.size1 != 0) {
		ret = McRead(dp->fd, next.buf1, next.size1);
		if (ret < 0) {
			next.size1 = 0;
			next.size2 = 0;
			goto send_next;
		}
		total = ret;
		next.dest1 = eedata;
		eedata += ret;
		if (next.size1 != ret) {
			next.size1 = ret;
			next.size2 = 0;
			ret = 0;
			goto send_next;
		}
		ret = 0;
	}
	while (left != 0) {
		size = left;
		if (left > MCSERV_BUFSIZE) {
			size = MCSERV_BUFSIZE;
		}
		ret = McRead(dp->fd, mcserv_buf, size); /* NOTE: bug: may reuse the buffer before DMA completes. */
		if (ret < 0) {
			next.size2 = 0;
			goto send_next;
		}
		if (ret != size) {
			/* a short read: its tail too goes in the struct */
			next.size2 = ret & MC_EE_LINE_MASK;
			if ((ret & MC_EE_LINE_MASK) != 0) {
				next.dest2 = eedata + (ret & ~MC_EE_LINE_MASK);
				memcpy(next.buf2, mcserv_buf + (ret & ~MC_EE_LINE_MASK), ret & MC_EE_LINE_MASK);
			}
			if (ret != next.size2) {
				sdd.data = (u_int)mcserv_buf;
				sdd.addr = (u_int)eedata;
				sdd.size = ret - next.size2;
				sdd.mode = 0;
				CpuSuspendIntr(&oldstat);
				sceSifSetDma(&sdd, 1); /* NOTE: bug: ignores DMA queue failure. */
				CpuResumeIntr(oldstat);
			}
		} else {
			sdd.data = (u_int)mcserv_buf;
			sdd.addr = (u_int)eedata;
			sdd.size = ret;
			sdd.mode = 0;
			CpuSuspendIntr(&oldstat);
			sceSifSetDma(&sdd, 1); /* NOTE: bug: ignores DMA queue failure. */
			CpuResumeIntr(oldstat);
		}
		total += ret;
		left -= ret;
		eedata += ret;
		if (ret != size) {
			ret = 0;
			goto send_next;
		}
		ret = 0;
	}
	if (next.size2 != 0) {
		ret = McRead(dp->fd, next.buf2, next.size2);
		if (ret < 0) {
			next.size2 = 0;
			goto send_next;
		}
		total += ret;
		next.size2 = ret;
		ret = 0;
	}
send_next:
	sdd.data = (u_int)&next;
	sdd.addr = (u_int)dp->param;
	sdd.size = sizeof(next); /* NOTE: bug: sends uninitialized fields and padding. */
	sdd.mode = 0;
	CpuSuspendIntr(&oldstat);
	id = sceSifSetDma(&sdd, 1); /* NOTE: bug: ignores DMA queue failure. */
	CpuResumeIntr(oldstat);
	mcserv_wait_dma(id);
	if (ret != 0) {
		return ret;
	}
	return total;
}

/* Writes the head sent in the request, then the rest fetched from the EE's buffer. */
static int _McWrite(void *buf)
{
	struct mc_ord_param *dp = buf;
	sceSifReceiveData rd;
	int written;
	int size;
	int ret;

	written = 0;
	if (dp->origin != 0) {
		ret = McWrite(dp->fd, dp->data, dp->origin);
		if (ret != dp->origin) {
			return ret;
		}
		written = ret;
	}
	while (dp->size != 0) {
		if (dp->size > MCSERV_BUFSIZE) {
			size = MCSERV_BUFSIZE;
		} else {
			size = dp->size;
		}
		sceSifGetOtherData(&rd, dp->buffer, mcserv_buf, size, 0); /* NOTE: bug: uses stale data on failure. */
		ret = McWrite(dp->fd, mcserv_buf, size);
		if (ret != size) {
			/* a short write: what was written so far, or the error */
			if (ret >= 0) {
				return ret + written;
			}
			return ret;
		}
		written += size;
		dp->size -= size;
		dp->buffer += size;
	}
	return written;
}

/* Sends the entries one at a time into the EE's table; a negative limit requests just the count. */
static int _McGetDir(void *buf)
{
	struct mc_fname_param *np = buf;
	u_int id;
	int count;
	int flags;
	int ret;
	sceSifDmaData sdd;
	int oldstat;

	count = 0;
	id = 0;
	flags = np->flags;
	if (np->maxent < 0) {
		return McGetDir(np->port, np->slot, np->name, flags & MC_GETDIR_FLAGS, -1, NULL);
	}
	np->maxent--;
	while (np->maxent != -1) {
		ret = McGetDir(np->port, np->slot, np->name, flags & MC_GETDIR_FLAGS, 1,
		    (sceMcTblGetDir *)mcserv_buf); /* NOTE: bug: may reuse the buffer before DMA completes. */
		if (ret < 0) {
			return ret;
		}
		if (ret == 0) {
			break;
		}
		sdd.data = (u_int)mcserv_buf;
		sdd.addr = (u_int)np->table;
		sdd.size = sizeof(sceMcTblGetDir);
		sdd.mode = 0;
		CpuSuspendIntr(&oldstat);
		id = sceSifSetDma(&sdd, 1); /* NOTE: bug: ignores DMA queue failure. */
		CpuResumeIntr(oldstat);
		count++;
		flags = MC_GETDIR_NEXT;
		np->table++;
		np->maxent--;
	}
	if (id == 0) {
		return count;
	}
	mcserv_wait_dma(id);
	return count;
}

/* Changes the current directory and sends the new one to the EE. */
static int _McChDir(void *buf)
{
	struct mc_fname_param *np = buf;
	u_int id;
	int ret;
	sceSifDmaData sdd;
	int oldstat;

	ret = McChDir(np->port, np->slot, np->name, mcserv_buf);
	sdd.data = (u_int)mcserv_buf;
	sdd.addr = (u_int)np->table;
	sdd.size = MC_PATH_SIZE; /* NOTE: bug: sends stale data if McChDir fails. */
	sdd.mode = 0;
	CpuSuspendIntr(&oldstat);
	id = sceSifSetDma(&sdd, 1); /* NOTE: bug: ignores DMA queue failure. */
	CpuResumeIntr(oldstat);
	mcserv_wait_dma(id);
	return ret;
}

static int _McFormat(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McFormat(dp->port, dp->slot);
}

static int _McUnformat(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McUnformat(dp->port, dp->slot);
}

/* Sends the EE the type, the free space and the format of the card, as asked. */
static int _McGetInfo(void *buf)
{
	struct mc_ord_param *dp = buf;
	u_int id;
	int free;
	int ret;
	struct mc_next_param next;
	sceSifDmaData sdd;
	int oldstat;

	free = 0;
	ret = McDetectCard2(dp->port, dp->slot);
	if (dp->origin != 0) {
		next.size1 = McGetMcType(dp->port, dp->slot);
	}
	if (ret < sceMcResChangedCard) {
		next.size2 = 0;
		next.format = 0;
		goto send;
	}
	if (dp->offset != 0) {
		free = McGetFreeClusters(dp->port, dp->slot);
		if (free < 0) {
			free = MC_RES_NO_FREE;
			next.size2 = 0;
			next.size1 = 0;
			next.format = 0;
		} else {
			next.size2 = free;
		}
	}
	if (dp->size != 0 && free >= 0) {
		next.format = McGetFormat(dp->port, dp->slot) > 0;
	}
send:
	sdd.data = (u_int)&next;
	sdd.addr = (u_int)dp->param;
	sdd.size = sizeof(next); /* NOTE: bug: sends uninitialized fields and padding. */
	sdd.mode = 0;
	CpuSuspendIntr(&oldstat);
	id = sceSifSetDma(&sdd, 1); /* NOTE: bug: ignores DMA queue failure. */
	CpuResumeIntr(oldstat);
	mcserv_wait_dma(id);
	if (free < 0) {
		return free;
	}
	return ret;
}

static int _McGetEntSpace(void *buf)
{
	struct mc_fname_param *np = buf;

	return McGetEntSpace(np->port, np->slot, np->name);
}

static int _McDelete(void *buf)
{
	struct mc_fname_param *np = buf;

	return McDelete(np->port, np->slot, np->name, np->flags);
}

static int _McFlush(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McFlush(dp->fd);
}

/* Fetches the new entry from the EE and sets the fields the flags name. */
static int _McSetFileInfo(void *buf)
{
	struct mc_fname_param *np = buf;
	sceSifReceiveData rd;

	sceSifGetOtherData(&rd, np->table, mcserv_buf, sizeof(sceMcTblGetDir),
	    0); /* NOTE: bug: uses stale data on failure. */
	return McSetFileInfo(np->port, np->slot, np->name, (sceMcTblGetDir *)mcserv_buf, np->flags);
}

static int _McCheckBlock(void *buf)
{
	struct mc_ord_param *dp = buf;

	return McCheckBlock(dp->port, dp->slot, dp->offset);
}
