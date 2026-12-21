/* libmc 2320: memory card access through the mcserv RPC server. Only
 * sceMcInit and sceMcGetSlotMax wait for the reply themselves. */

#include <stdio.h>
#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <libmc.h>

#define UNCACHED(p) ((void *)((u_int)(p) | 0x20000000))

#define MCSERV_RPC_ID   0x80000400
#define MC_BIND_DELAY   0x100000
#define MC_RPC_ERROR_BASE   (-100)

#define MC_DMA_ALIGN    16
#define MC_CACHE_LINE   64
#define MC_REPLY_WORDS  (MC_CACHE_LINE / sizeof(int))
#define MC_PATH_SIZE    1024

/* The server returns one word, plus both versions on initialization.
 * The last word of the reply buffer is for clients of _lmcGetClientPtr. */
enum {
	MC_RESULT,
	MC_MCSERV_VERSION,
	MC_MCMAN_VERSION,
	MC_INIT_WORDS,
	MC_SEMA_ID = MC_REPLY_WORDS - 1
};

/* the oldest releases of the IOP modules this library works with */
#define MCSERV_MIN_VERSION  0x20a
#define MCMAN_MIN_VERSION   0x20e

#define MC_SYNC_WAIT    0
#define MC_SYNC_TICKS   60      /* the wait between two checks of a request in progress */

/* with the sceMcFileInfo flags: the entry name, for sceMcRename */
#define MC_FILEINFO_NAME    0x10

/* server functions */
enum {
	MC_RPC_GET_INFO = 1,
	MC_RPC_OPEN,
	MC_RPC_CLOSE,
	MC_RPC_SEEK,
	MC_RPC_READ,
	MC_RPC_WRITE,
	MC_RPC_FLUSH = 10,
	MC_RPC_CHDIR = 12,
	MC_RPC_GET_DIR,
	MC_RPC_SET_INFO,
	MC_RPC_DELETE,
	MC_RPC_FORMAT,
	MC_RPC_UNFORMAT,
	MC_RPC_GET_ENT,
	MC_RPC_CHANGE_PRIO = 20,
	MC_RPC_GET_SLOT_MAX,
	MC_RPC_INIT = 0xfe
};

/* arguments of the calls on open files and on whole cards */
struct mc_ord_param {
	int fd;
	int port;
	int slot;
	int size;               /* GET_INFO requests format status */
	int offset;             /* GET_INFO requests free space */
	int origin;             /* seek mode, write head length, thread priority or GET_INFO type request */
	void *buffer;
	struct mc_next_param *param;
	u_char data[MC_DMA_ALIGN];
};

/* arguments of the calls taking a path */
struct mc_fname_param {
	int port;
	int slot;
	int flags;
	int maxent;
	void *table;            /* directory entries, file information or the current path */
	char name[MC_PATH_SIZE];
};

/* The server sends read fragments or card information by DMA. */
struct mc_next_param {
	int size1;                  /* sceMcGetInfo: the card type */
	int size2;                  /* sceMcGetInfo: free clusters (blocks on PS1 and PDA cards) */
	u_char *dest1;
	u_char *dest2;
	u_char buf1[MC_CACHE_LINE];
	u_char buf2[MC_CACHE_LINE];
	int format;
	int pad[11];                /* unused, but part of the layout */
};

static char __ps2_libinfo__[16] = "PsIIlibmc   2320";

static int mcRunCmdNo = 0;              /* function in progress */
static int semaidRegFunc = -1;          /* held from a call to its sync */
static sceSifClientData mcClientID __attribute__((aligned(64)));
static int *typeAddr;
static int *freeAddr;
static int *formAddr;
static sceMcTblGetDir buffFileInfo __attribute__((aligned(64)));
static struct mc_ord_param sifParamOrd __attribute__((aligned(64)));
static struct mc_fname_param sifParamFname;
static struct mc_next_param sifParamNext __attribute__((aligned(64)));
static char currentDir[MC_PATH_SIZE] __attribute__((aligned(64)));
static int retval[MC_REPLY_WORDS] __attribute__((aligned(64)));

/* All requests share one client and one set of packet buffers. */
#define MC_BEGIN() { \
    if (PollSema(semaidRegFunc) < 0) { \
        return sceMcErrSemapho; \
    } \
    if (mcClientID.serve == 0) { \
        SignalSema(semaidRegFunc); \
        return sceMcErrUnbind; \
    } \
}

#define MC_CHECK_PATH(path) { \
    if ((path) == 0 || *(path) == '\0') { \
        SignalSema(semaidRegFunc); \
        return sceMcErrNullStr; \
    } \
}

#define MC_COPY_PATH(path) { \
    strncpy(sifParamFname.name, path, sizeof(sifParamFname.name) - 1); \
    sifParamFname.name[sizeof(sifParamFname.name) - 1] = '\0'; \
}

/* On success sceMcSync releases the semaphore. */
#define MC_CALL_ASYNC(ret, rpc, packet, cmd, callback, arg) { \
    (ret) = sceSifCallRpc(&mcClientID, (rpc), SIF_RPCM_NOWAIT, &(packet), sizeof(packet), retval, \
        sizeof(int), (callback), (arg)); \
    if ((ret) == 0) { \
        mcRunCmdNo = (cmd); \
    } else { \
        SignalSema(semaidRegFunc); \
    } \
}

int sceMcInit(void)
{
	struct SemaParam sp;
	int ret;
	int delay;

	if (semaidRegFunc < 0) {
		sp.option = 0;
		sp.initCount = 1;
		sp.maxCount = 1;
		semaidRegFunc = CreateSema(&sp); /* NOTE: bug: creation failure leaves no semaphore for later calls */
	}
	sceMcSync(MC_SYNC_WAIT, 0, 0);
	WaitSema(semaidRegFunc);
	sceSifInitRpc(0);
	while (1) {
		if (sceSifBindRpc(&mcClientID, MCSERV_RPC_ID, 0) < 0) {
			printf("bind error libmc \n");
			while (1) {
			}
		}
		if (mcClientID.serve) {
			break;
		}
		for (delay = 0; delay < MC_BIND_DELAY; delay++) {
			/* give the server time to start */
		}
	}
	ret = sceSifCallRpc(&mcClientID, MC_RPC_INIT, 0, &sifParamOrd, sizeof(sifParamOrd), retval,
	    MC_INIT_WORDS * sizeof(int), 0, 0);
	SignalSema(semaidRegFunc);
	if (ret < 0) {
		mcClientID.serve = 0;
		return ret + MC_RPC_ERROR_BASE;
	}
	if (retval[MC_MCSERV_VERSION] < MCSERV_MIN_VERSION) {
		printf("libmc: too old release of mcserv.irx\n");
		mcClientID.serve = 0;
		return sceMcIniOldMcserv;
	}
	if (retval[MC_MCMAN_VERSION] < MCMAN_MIN_VERSION) {
		printf("libmc: too old release of mcman.irx\n");
		mcClientID.serve = 0;
		return sceMcIniOldMcman;
	}
	return retval[MC_RESULT];
}

sceSifClientData *_lmcGetClientPtr(int **rbuf, int **cmd)
{
	*rbuf = retval;
	*cmd = &mcRunCmdNo;
	retval[MC_SEMA_ID] = semaidRegFunc;
	return &mcClientID;
}

int sceMcChangeThreadPriority(int level)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.origin = level;
	MC_CALL_ASYNC(ret, MC_RPC_CHANGE_PRIO, sifParamOrd, sceMcFuncChgPrior, 0, 0);
	return ret;
}

int sceMcGetSlotMax(int port)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.port = port;
	ret = sceSifCallRpc(&mcClientID, MC_RPC_GET_SLOT_MAX, 0, &sifParamOrd, sizeof(sifParamOrd), retval, sizeof(int),
	    0, 0);
	if (ret != 0) {
		SignalSema(semaidRegFunc);
		return ret;
	}
	SignalSema(semaidRegFunc);
	return retval[MC_RESULT];
}

int sceMcOpen(int port, int slot, const char *name, int mode)
{
	int ret;

	MC_BEGIN();
	MC_CHECK_PATH(name);
	MC_COPY_PATH(name);
	sifParamFname.port = port;
	sifParamFname.flags = mode;
	sifParamFname.slot = slot;
	MC_CALL_ASYNC(ret, MC_RPC_OPEN, sifParamFname, sceMcFuncNoOpen, 0, 0);
	return ret;
}

int sceMcMkdir(int port, int slot, const char *name)
{
	int ret;

	ret = sceMcOpen(port, slot, name, sceMcFileCreateDir);
	if (ret == 0) {
		mcRunCmdNo = sceMcFuncNoMkdir;
	}
	return ret;
}

int sceMcClose(int fd)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.fd = fd;
	MC_CALL_ASYNC(ret, MC_RPC_CLOSE, sifParamOrd, sceMcFuncNoClose, 0, 0);
	return ret;
}

int sceMcSeek(int fd, int offset, int mode)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.fd = fd;
	sifParamOrd.offset = offset;
	sifParamOrd.origin = mode;
	MC_CALL_ASYNC(ret, MC_RPC_SEEK, sifParamOrd, sceMcFuncNoSeek, 0, 0);
	return ret;
}

/* Copies the head and tail sent separately from the cache lines transferred by DMA. */
static void mceIntrReadFixAlign(void *data)
{
	struct mc_next_param *next = UNCACHED(data);
	u_char *dest;
	int i;

	if (next->size1) {
		dest = next->dest1;
		for (i = 0; i < next->size1; i++) {
			*dest++ = next->buf1[i];
		}
	}
	if (next->size2) {
		dest = next->dest2;
		for (i = 0; i < next->size2; i++) {
			*dest++ = next->buf2[i];
		}
	}
}

int sceMcRead(int fd, void *buff, int size)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.fd = fd;
	sifParamOrd.param = &sifParamNext;
	sifParamOrd.buffer = buff;
	sifParamOrd.size = size;
	sceSifWriteBackDCache(buff, size);
	sceSifWriteBackDCache(&sifParamNext, sizeof(sifParamNext));
	MC_CALL_ASYNC(ret, MC_RPC_READ, sifParamOrd, sceMcFuncNoRead, mceIntrReadFixAlign, &sifParamNext);
	return ret;
}

int sceMcWrite(int fd, const void *buff, int size)
{
	const u_char *p = buff;
	u_int base;
	u_int len;
	u_int i;
	int ret;

	MC_BEGIN();
	sifParamOrd.fd = fd;
	if (size <= MC_DMA_ALIGN) {
		sifParamOrd.origin = size;
		sifParamOrd.size = 0;
		sifParamOrd.buffer = 0;
	} else {
		/* Send up to the next DMA boundary, a full quadword if already aligned. */
		base = (u_int)p - MC_DMA_ALIGN;
		len = (((u_int)p - 1) & ~(MC_DMA_ALIGN - 1)) - base;
		sifParamOrd.origin = len;
		sifParamOrd.size = size - len;
		sifParamOrd.buffer = (void *)(p + len);
	}
	for (i = 0; i < sifParamOrd.origin; i++) { /* NOTE: bug: a negative size overruns data */
		sifParamOrd.data[i] = p[i];
	}
	FlushCache(WRITEBACK_DCACHE);
	MC_CALL_ASYNC(ret, MC_RPC_WRITE, sifParamOrd, sceMcFuncNoWrite, 0, 0);
	return ret;
}

/* wakes the thread sleeping in mcDelayThread */
static void mcHearAlarm(int id, u_short time, void *thread)
{
	iWakeupThread((int)thread);
	ExitHandler();
}

static void mcDelayThread(u_short ticks)
{
	SetAlarm(ticks, mcHearAlarm, (void *)GetThreadId());
	SleepThread(); /* NOTE: bug: a failed SetAlarm can leave the thread asleep */
}

/* Reports the pending command even when a poll finds it still running. */
int sceMcSync(int mode, int *cmd, int *result)
{
	int busy;

	if (mcRunCmdNo == 0) {
		return sceMcExecIdle;
	}
	busy = sceSifCheckStatRpc(&mcClientID.rpcd);
	if (mode == MC_SYNC_WAIT && busy) {
		while (sceSifCheckStatRpc(&mcClientID.rpcd)) {
			mcDelayThread(MC_SYNC_TICKS);
		}
		busy = 0;
	}
	busy = busy ? sceMcExecRun : sceMcExecFinish;
	if (cmd) {
		*cmd = mcRunCmdNo;
	}
	if (busy != sceMcExecRun) {
		mcRunCmdNo = 0;
		if (result) {
			*result = retval[MC_RESULT];
		}
		SignalSema(semaidRegFunc);
	}
	return busy;
}

static void mceGetInfoApdx(void *data)
{
	struct mc_next_param *next = UNCACHED(data);

	if (typeAddr) {
		*typeAddr = next->size1;
	}
	if (freeAddr) {
		*freeAddr = next->size2;
	}
	if (formAddr) {
		*formAddr = next->format;
	}
}

int sceMcGetInfo(int port, int slot, int *type, int *free, int *format)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.port = port;
	sifParamOrd.slot = slot;
	sifParamOrd.param = &sifParamNext;
	if (type) {
		sifParamOrd.origin = 1;
	} else {
		sifParamOrd.origin = 0;
	}
	if (free) {
		sifParamOrd.offset = 1;
	} else {
		sifParamOrd.offset = 0;
	}
	if (format) {
		sifParamOrd.size = 1;
	} else {
		sifParamOrd.size = 0;
	}
	typeAddr = type;
	freeAddr = free;
	formAddr = format;
	sceSifWriteBackDCache(&sifParamNext, sizeof(sifParamNext));
	MC_CALL_ASYNC(ret, MC_RPC_GET_INFO, sifParamOrd, sceMcFuncNoCardInfo, mceGetInfoApdx, &sifParamNext);
	return ret;
}

/* Requests only the entry count when maxent is negative. */
int sceMcGetDir(int port, int slot, const char *name, u_int mode, int maxent, sceMcTblGetDir *table)
{
	int ret;

	MC_BEGIN();
	MC_CHECK_PATH(name);
	sifParamFname.port = port;
	sifParamFname.slot = slot;
	sifParamFname.flags = mode;
	sifParamFname.maxent = maxent;
	sifParamFname.table = table;
	MC_COPY_PATH(name);
	if (maxent >= 0) {
		sceSifWriteBackDCache(table, maxent * sizeof(sceMcTblGetDir));
	}
	MC_CALL_ASYNC(ret, MC_RPC_GET_DIR, sifParamFname, sceMcFuncNoGetDir, 0, 0);
	return ret;
}

/* Copies the server reply to the caller of sceMcChdir. */
static void mceStorePwd(void *data)
{
	int len;

	if (data) { /* NOTE: bug: a failed chdir can leave currentDir unterminated */
		len = strlen(UNCACHED(currentDir)) < sizeof(currentDir) ? strlen(UNCACHED(currentDir))
		                                                        : sizeof(currentDir) - 1;
		memcpy(data, UNCACHED(currentDir), len);
		((char *)data)[len] = '\0';
	}
}

int sceMcChdir(int port, int slot, const char *newDir, char *curDir)
{
	int ret;

	MC_BEGIN();
	MC_CHECK_PATH(newDir);
	sifParamFname.port = port;
	sifParamFname.table = currentDir;
	sifParamFname.slot = slot;
	MC_COPY_PATH(newDir);
	sceSifWriteBackDCache(currentDir, sizeof(currentDir));
	MC_CALL_ASYNC(ret, MC_RPC_CHDIR, sifParamFname, sceMcFuncNoChDir, mceStorePwd, curDir);
	return ret;
}

int sceMcFormat(int port, int slot)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.slot = slot;
	sifParamOrd.port = port;
	MC_CALL_ASYNC(ret, MC_RPC_FORMAT, sifParamOrd, sceMcFuncNoFormat, 0, 0);
	return ret;
}

int sceMcDelete(int port, int slot, const char *name)
{
	int ret;

	MC_BEGIN();
	MC_CHECK_PATH(name);
	MC_COPY_PATH(name);
	sifParamFname.port = port;
	sifParamFname.slot = slot;
	sifParamFname.flags = 0;
	MC_CALL_ASYNC(ret, MC_RPC_DELETE, sifParamFname, sceMcFuncNoDelete, 0, 0);
	return ret;
}

int sceMcFlush(int fd)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.fd = fd;
	MC_CALL_ASYNC(ret, MC_RPC_FLUSH, sifParamOrd, sceMcFuncNoFlush, 0, 0);
	return ret;
}

int sceMcSetFileInfo(int port, int slot, const char *name, const sceMcTblGetDir *info, u_int valid)
{
	int ret;

	MC_BEGIN();
	MC_CHECK_PATH(name);
	sifParamFname.port = port;
	sifParamFname.slot = slot;
	valid &= sceMcFileInfoCreate | sceMcFileInfoModify | sceMcFileInfoAttr;
	sifParamFname.flags = valid;
	buffFileInfo = *info;
	sifParamFname.table = &buffFileInfo;
	MC_COPY_PATH(name);
	FlushCache(WRITEBACK_DCACHE);
	MC_CALL_ASYNC(ret, MC_RPC_SET_INFO, sifParamFname, sceMcFuncNoFileInfo, 0, 0);
	return ret;
}

/* A rename is a file information change of the entry name only. */
int sceMcRename(int port, int slot, const char *oldName, const char *newName)
{
	int ret;

	MC_BEGIN();
	if (oldName == 0 || *oldName == '\0' || newName == 0) {
		SignalSema(semaidRegFunc);
		return sceMcErrNullStr;
	}
	sifParamFname.port = port;
	sifParamFname.slot = slot;
	sifParamFname.flags = MC_FILEINFO_NAME;
	MC_COPY_PATH(oldName);
	strncpy((char *)buffFileInfo.EntryName, newName, sizeof(buffFileInfo.EntryName));
	buffFileInfo.EntryName[sizeof(buffFileInfo.EntryName) - 1] = '\0';
	sifParamFname.table = &buffFileInfo;
	FlushCache(WRITEBACK_DCACHE);
	MC_CALL_ASYNC(ret, MC_RPC_SET_INFO, sifParamFname, sceMcFuncNoRename, 0, 0);
	return ret;
}

int sceMcUnformat(int port, int slot)
{
	int ret;

	MC_BEGIN();
	sifParamOrd.slot = slot;
	sifParamOrd.port = port;
	MC_CALL_ASYNC(ret, MC_RPC_UNFORMAT, sifParamOrd, sceMcFuncNoUnformat, 0, 0);
	return ret;
}

int sceMcGetEntSpace(int port, int slot, const char *path)
{
	int ret;

	MC_BEGIN();
	MC_CHECK_PATH(path);
	sifParamFname.port = port;
	sifParamFname.slot = slot;
	MC_COPY_PATH(path);
	MC_CALL_ASYNC(ret, MC_RPC_GET_ENT, sifParamFname, sceMcFuncNoEntSpace, 0, 0);
	return ret;
}
