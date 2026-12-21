/* Memory cards, SBIOS calls 144 to 160. The kernel issues one request at
 * a time to mcserv and gets the result through its end function. */

#include "sifrpc.h"
#include "mc.h"

#define MCSERV_RPC_ID       0x80000400
#define MCSERV_MIN_VERSION  0x20a
#define MCMAN_MIN_VERSION   0x20e
#define MC_FILEINFO_NAME    0x10

/* Linux memory card paths */
#define PS2MC_PATH_MAX      1023
#define PS2MC_BASEDIR       "BWLINUX"

#define sceMcErrUnbind       -100
#define sceMcResDeniedPermit -5
#define sceMcFileCreateDir   0x0040

#define sceMcFileInfoCreate  0x01
#define sceMcFileInfoModify  0x02
#define sceMcFileInfoAttr    0x04

#define sceMcFileAttrReadable    0x0001
#define sceMcFileAttrWriteable   0x0002
#define sceMcFileAttrExecutable  0x0004
#define sceMcFileAttrDupProhibit 0x0008
#define sceMcFileAttrPDAExec     0x0800
#define sceMcFileAttrPS1         0x1000
#define sceMcFileAttrHidden      0x2000
#define sceMcFileAttrExists      0x8000

/* An entry must exist and have neither the hidden bit nor bit 14 set. */
#define MC_ATTR_CHECK_MASK (sceMcFileAttrExists | 0x4000 | sceMcFileAttrHidden)

/* the attributes a caller may change */
#define MC_ATTR_CHANGE_MASK (sceMcFileAttrReadable | sceMcFileAttrWriteable | sceMcFileAttrExecutable | \
                             sceMcFileAttrDupProhibit | sceMcFileAttrPDAExec | sceMcFileAttrPS1)

/* The server writes the read fragments and the card information by DMA. */
#define MC_UNCACHED(p) ((void *)((u_int)(p) | 0x20000000))

/* server functions */
enum {
	MC_RPC_GET_INFO = 1,
	MC_RPC_OPEN,
	MC_RPC_CLOSE,
	MC_RPC_SEEK,
	MC_RPC_READ,
	MC_RPC_WRITE,
	MC_RPC_FLUSH = 10,
	MC_RPC_GET_DIR = 13,
	MC_RPC_SET_INFO,
	MC_RPC_DELETE,
	MC_RPC_FORMAT,
	MC_RPC_UNFORMAT,
	MC_RPC_GET_ENT,
	MC_RPC_INIT = 0xfe
};

#define MC_DMA_ALIGN 16

/* arguments of the calls on open files and on whole cards */
struct mc_ord_param {
	int fd;
	int port;
	int slot;
	int size;                   /* GET_INFO requests format status */
	int offset;                 /* GET_INFO requests free space */
	int origin;                 /* GET_INFO requests card type, WRITE counts bytes in data */
	void *buffer;
	void *param;
	u_char data[MC_DMA_ALIGN];
};

/* arguments of the calls taking a path */
struct mc_fname_param {
	int port;
	int slot;
	int flags;
	int maxent;
	void *table;
	char name[PS2MC_PATH_MAX + 1];
};

/* filled by the server: ends of a read not aligned to the cache lines, and
 * the card information */
struct mc_next_param {
	int size1;                  /* sceMcGetInfo: the card type */
	int size2;                  /* sceMcGetInfo: the free space */
	u_char *dest1;
	u_char *dest2;
	u_char buf1[EE_CACHE_LINE];
	u_char buf2[EE_CACHE_LINE];
	int format;
	int pad[11];                /* unused, but part of the layout */
};

typedef struct {
	u_char Resv2;
	u_char Sec;
	u_char Min;
	u_char Hour;
	u_char Day;
	u_char Month;
	u_short Year;
} sceMcStDateTime;

typedef struct {
	sceMcStDateTime _Create;
	sceMcStDateTime _Modify;
	u_int FileSizeByte;
	u_short AttrFile;
	u_short Reserve1;
	u_int Reserve2;
	u_int PdaAplNo;
	u_char EntryName[32];
} sceMcTblGetDir;

struct mc_rpc_stat {
	int result;
	int mcserv_version;
	int mcman_version;
};

enum {
	MC_BIND,
	MC_CHECK_VERSION
};

static int initStage = MC_BIND;
static sceSifClientData mcClientID;
static int *typeAddr;
static int *freeAddr;
static int *formAddr;
static sceMcTblGetDir buffFileInfo __attribute__((aligned(EE_CACHE_LINE)));
static struct mc_ord_param sifParamOrd __attribute__((aligned(EE_CACHE_LINE)));
static struct mc_fname_param sifParamFname __attribute__((aligned(EE_CACHE_LINE)));
static struct mc_next_param sifParamNext __attribute__((aligned(EE_CACHE_LINE)));
static union {
	struct mc_rpc_stat stat;
	u_char bytes[EE_CACHE_LINE];
} retval __attribute__((aligned(EE_CACHE_LINE)));

static void _mcsetfileinfo_end(void *p);

static __inline__ void mcCopyName(char *d, const char *s, int n)
{
	while (n-- && (*d++ = *s++)) {
	}
}

#define MC_COPY_PATH(path)                                        \
    {                                                             \
        mcCopyName(sifParamFname.name, path, PS2MC_PATH_MAX);      \
        sifParamFname.name[PS2MC_PATH_MAX] = '\0';                 \
    }

/* The first component must be the Linux directory, if one is set. */
static int mcCheckPath(const char *path)
{
	const char *p = PS2MC_BASEDIR;

	if (!*p) {
		return 0;
	}
	if (*path++ != '/') {
		return -1;
	}
	while (*p) {
		if (*path++ != *p++) {
			return -1;
		}
	}
	if (*path != '/' && *path != '\0') {
		return -1;
	}
	return 0;
}

static void _mcinit_end(void *p)
{
	struct sbr_common_arg *arg = p;

	arg->result = 0;
	switch (initStage) {
	case MC_BIND:
		if (mcClientID.serve) {
			initStage = MC_CHECK_VERSION;
		} else {
			arg->result = -1;
		}
		break;
	case MC_CHECK_VERSION:
		if (retval.stat.mcserv_version < MCSERV_MIN_VERSION || retval.stat.mcman_version < MCMAN_MIN_VERSION
		    || retval.stat.result) {
			arg->result = -1;
		} else {
			arg->result = 1;
		}
		initStage = MC_BIND;
		break;
	}
	arg->func(arg->para, arg->result);
}

/* The first call binds the server, the second checks both IOP modules. */
int sbcall_mcinit(struct sbr_common_arg *arg)
{
	switch (initStage) {
	case MC_BIND:
		memset(&mcClientID, 0, sizeof(mcClientID));
		return sceSifBindRpc(&mcClientID, MCSERV_RPC_ID, SIF_RPCM_NOWAIT, _mcinit_end, arg);
	case MC_CHECK_VERSION:
		memset(&sifParamOrd, 0, sizeof(sifParamOrd));
		return sceSifCallRpc(&mcClientID, MC_RPC_INIT, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd),
		    &retval, sizeof(retval.stat), _mcinit_end, arg);
	}
	return -1;
}

static void _mc_end(void *p)
{
	struct sbr_common_arg *arg = p;

	arg->result = retval.stat.result;
	arg->func(arg->para, arg->result);
}

int sbcall_mcopen(struct sbr_common_arg *arg)
{
	struct sbr_mc_open_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->name)) {
		return -1;
	}
	MC_COPY_PATH(a->name);
	sifParamFname.flags = a->mode;
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	return sceSifCallRpc(&mcClientID, MC_RPC_OPEN, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcmkdir(struct sbr_common_arg *arg)
{
	struct sbr_mc_mkdir_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->name)) {
		return -1;
	}
	MC_COPY_PATH(a->name);
	sifParamFname.flags = sceMcFileCreateDir;
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	return sceSifCallRpc(&mcClientID, MC_RPC_OPEN, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcclose(struct sbr_common_arg *arg)
{
	struct sbr_mc_close_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.fd = a->fd;
	return sceSifCallRpc(&mcClientID, MC_RPC_CLOSE, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcseek(struct sbr_common_arg *arg)
{
	struct sbr_mc_seek_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.fd = a->fd;
	sifParamOrd.offset = a->offset;
	sifParamOrd.origin = a->mode;
	return sceSifCallRpc(&mcClientID, MC_RPC_SEEK, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

/* Copies the ends of the read that could not be sent directly by DMA. */
static void _mcread_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct mc_next_param *next = MC_UNCACHED(&sifParamNext);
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
	arg->result = retval.stat.result;
	arg->func(arg->para, arg->result);
}

int sbcall_mcread(struct sbr_common_arg *arg)
{
	struct sbr_mc_read_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.fd = a->fd;
	sifParamOrd.buffer = a->buff;
	sifParamOrd.size = a->size;
	sifParamOrd.param = &sifParamNext;
	sceSifWriteBackDCache(a->buff, a->size);
	sceSifWriteBackDCache(&sifParamNext, sizeof(sifParamNext));
	return sceSifCallRpc(&mcClientID, MC_RPC_READ, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mcread_end, arg);
}

int sbcall_mcwrite(struct sbr_common_arg *arg)
{
	struct sbr_mc_write_arg *a = arg->arg;
	u_int len;
	u_int i;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	/* Send short writes and the unaligned head of longer writes in the request. */
	sifParamOrd.fd = a->fd;
	if (a->size <= MC_DMA_ALIGN) {
		sifParamOrd.origin = a->size;
		sifParamOrd.size = 0;
		sifParamOrd.buffer = 0;
	} else {
		len = (((u_int)a->buff - 1) & ~(MC_DMA_ALIGN - 1)) + MC_DMA_ALIGN - (u_int)a->buff;
		sifParamOrd.origin = len;
		sifParamOrd.size = a->size - len;
		sifParamOrd.buffer = (u_char *)a->buff + len;
	}
	for (i = 0; i < sifParamOrd.origin; i++) {
		sifParamOrd.data[i] = ((u_char *)a->buff)[i];
	}
	sceSifWriteBackDCache(a->buff, a->size);
	return sceSifCallRpc(&mcClientID, MC_RPC_WRITE, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

static void _mcgetinfo_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct mc_next_param *next = MC_UNCACHED(&sifParamNext);

	if (typeAddr) {
		*typeAddr = next->size1;
	}
	if (freeAddr) {
		*freeAddr = next->size2;
	}
	if (formAddr) {
		*formAddr = next->format;
	}
	arg->result = retval.stat.result;
	arg->func(arg->para, arg->result);
}

int sbcall_mcgetinfo(struct sbr_common_arg *arg)
{
	struct sbr_mc_getinfo_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.port = a->port;
	sifParamOrd.slot = a->slot;
	sifParamOrd.param = &sifParamNext;
	if (a->type) {
		sifParamOrd.origin = 1;
	} else {
		sifParamOrd.origin = 0;
	}
	if (a->free) {
		sifParamOrd.offset = 1;
	} else {
		sifParamOrd.offset = 0;
	}
	if (a->format) {
		sifParamOrd.size = 1;
	} else {
		sifParamOrd.size = 0;
	}
	typeAddr = a->type;
	freeAddr = a->free;
	formAddr = a->format;
	sceSifWriteBackDCache(&sifParamNext, sizeof(sifParamNext));
	return sceSifCallRpc(&mcClientID, MC_RPC_GET_INFO, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mcgetinfo_end, arg);
}

int sbcall_mcgetdir(struct sbr_common_arg *arg)
{
	struct sbr_mc_getdir_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->name)) {
		return -1;
	}
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	sifParamFname.flags = a->mode;
	sifParamFname.maxent = a->maxent;
	sifParamFname.table = a->table;
	MC_COPY_PATH(a->name);
	if (a->maxent >= 0) {
		sceSifWriteBackDCache(a->table, a->maxent * sizeof(sceMcTblGetDir));
	}
	return sceSifCallRpc(&mcClientID, MC_RPC_GET_DIR, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname),
	    &retval, sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcformat(struct sbr_common_arg *arg)
{
	struct sbr_mc_format_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.port = a->port;
	sifParamOrd.slot = a->slot;
	return sceSifCallRpc(&mcClientID, MC_RPC_FORMAT, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcdelete(struct sbr_common_arg *arg)
{
	struct sbr_mc_delete_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->name)) {
		return -1;
	}
	MC_COPY_PATH(a->name);
	sifParamFname.flags = 0;
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	return sceSifCallRpc(&mcClientID, MC_RPC_DELETE, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname),
	    &retval, sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcflush(struct sbr_common_arg *arg)
{
	struct sbr_mc_flush_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.fd = a->fd;
	return sceSifCallRpc(&mcClientID, MC_RPC_FLUSH, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

/* Reads the old entry first to preserve the protected attribute bits. */
int sbcall_mcsetfileinfo(struct sbr_common_arg *arg)
{
	struct sbr_mc_setfileinfo_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->name)) {
		return -1;
	}
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	sifParamFname.flags = 0;
	sifParamFname.maxent = 1;
	sifParamFname.table = &buffFileInfo;
	MC_COPY_PATH(a->name);
	sceSifWriteBackDCache(&buffFileInfo, sizeof(buffFileInfo));
	return sceSifCallRpc(&mcClientID, MC_RPC_GET_DIR, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname),
	    &retval, sizeof(retval.stat.result), _mcsetfileinfo_end, arg);
}

static void _mcsetfileinfo_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_mc_setfileinfo_arg *a = arg->arg;
	int attr;
	int mask;
	u_int valid;

	arg->result = retval.stat.result;
	if (arg->result <= 0) {
		arg->func(arg->para, arg->result);
		return;
	}
	attr = buffFileInfo.AttrFile;
	if ((attr & MC_ATTR_CHECK_MASK) != sceMcFileAttrExists) {
		arg->result = sceMcResDeniedPermit;
		arg->func(arg->para, arg->result);
		return;
	}
	mask = MC_ATTR_CHANGE_MASK;
	memcpy(&buffFileInfo, a->info, sizeof(buffFileInfo));
	buffFileInfo.AttrFile = (buffFileInfo.AttrFile & mask) | (attr & ~mask);
	valid = a->valid & (sceMcFileInfoCreate | sceMcFileInfoModify | sceMcFileInfoAttr);
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	sifParamFname.flags = valid;
	sifParamFname.table = &buffFileInfo;
	MC_COPY_PATH(a->name);
	sceSifWriteBackDCache(&buffFileInfo, sizeof(buffFileInfo));
	/* Retry until the second request has been sent. */
	while (sceSifCallRpc(&mcClientID, MC_RPC_SET_INFO, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname),
	    &retval, sizeof(retval.stat.result), _mc_end, arg)) {
	}
}

int sbcall_mcrename(struct sbr_common_arg *arg)
{
	struct sbr_mc_rename_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->org)) {
		return -1;
	}
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	sifParamFname.flags = MC_FILEINFO_NAME;
	MC_COPY_PATH(a->org);
	mcCopyName((char *)buffFileInfo.EntryName, a->new, sizeof(buffFileInfo.EntryName));
	buffFileInfo.EntryName[sizeof(buffFileInfo.EntryName) - 1] = '\0';
	sifParamFname.table = &buffFileInfo;
	sceSifWriteBackDCache((void *)a->org, PS2MC_PATH_MAX);  /* redundant as written */
	sceSifWriteBackDCache((void *)a->new, sizeof(buffFileInfo.EntryName));  /* redundant as written */
	sceSifWriteBackDCache(&buffFileInfo, sizeof(buffFileInfo));
	return sceSifCallRpc(&mcClientID, MC_RPC_SET_INFO, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname),
	    &retval, sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcunformat(struct sbr_common_arg *arg)
{
	struct sbr_mc_unformat_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	sifParamOrd.port = a->port;
	sifParamOrd.slot = a->slot;
	return sceSifCallRpc(&mcClientID, MC_RPC_UNFORMAT, SIF_RPCM_NOWAIT, &sifParamOrd, sizeof(sifParamOrd), &retval,
	    sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mcgetentspace(struct sbr_common_arg *arg)
{
	struct sbr_mc_getentspace_arg *a = arg->arg;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (mcCheckPath(a->path)) {
		return -1;
	}
	sifParamFname.port = a->port;
	sifParamFname.slot = a->slot;
	MC_COPY_PATH(a->path);
	sceSifWriteBackDCache((void *)a->path, PS2MC_PATH_MAX);  /* redundant as written */
	return sceSifCallRpc(&mcClientID, MC_RPC_GET_ENT, SIF_RPCM_NOWAIT, &sifParamFname, sizeof(sifParamFname),
	    &retval, sizeof(retval.stat.result), _mc_end, arg);
}

int sbcall_mccall(struct sbr_common_arg *arg)
{
	struct sbr_mc_call_arg *a = arg->arg;
	int flags;

	if (!mcClientID.serve) {
		return sceMcErrUnbind;
	}
	if (a->flags & MC_CALL_WBDC) {
		DI(flags);
		WriteBackDCache();
		EI(flags);
	}
	return sceSifCallRpc(&mcClientID, a->fno, SIF_RPCM_NOWAIT, a->send, a->ssize, a->receive, a->rsize, _mc_end,
	    arg);    /* NOTE: bug: the reply goes to a->receive and the kernel gets the previous result */
}
