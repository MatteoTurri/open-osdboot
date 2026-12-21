/* libkernl 2340: IOP file system calls. The RPC reply tells the EE
 * whether fileio accepted the request. FS_END_CMD delivers the result
 * and wakes the caller unless it requested SCE_NOWAIT. */

#include <eekernel.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <sifdev.h>
#include <string.h>
#include <stdarg.h>
#include "libkernl_internal.h"

#define FS_SERVER      0x80000001
#define FS_END_CMD     0x80000011
#define FS_INTR_CMD    0x80000013

#define FS_MAXFILES    32
#define FS_PATHMAX     1024
#define FS_ARGMAX      1024
#define FS_RESERVED    0x10000000      /* set from reservation until close */

#define FS_EE_FLAGS    (FS_RESERVED | 0x80000000) /* stripped before open on the IOP */
#define FS_WRITE_SHIFT 4
#define FS_WRITE_ALIGN (1 << FS_WRITE_SHIFT)
#define FS_READ_ALIGN  64

#define E2BIG           7
#define EAGAIN          11

/* fileio server requests */
#define FS_INIT        0xff

#define FS_OPEN        0
#define FS_CLOSE       1
#define FS_READ        2
#define FS_WRITE       3
#define FS_LSEEK       4
#define FS_IOCTL       5
#define FS_REMOVE      6
#define FS_MKDIR       7
#define FS_RMDIR       8
#define FS_DOPEN       9
#define FS_DCLOSE      10
#define FS_DREAD       11
#define FS_GETSTAT     12
#define FS_CHSTAT      13
#define FS_FORMAT      14
#define FS_ADDDRV      15
#define FS_DELDRV      16
#define FS_RENAME      17
#define FS_CHDIR       18
#define FS_SYNC        19
#define FS_MOUNT       20
#define FS_UMOUNT      21
#define FS_LSEEK64     22
#define FS_DEVCTL      23
#define FS_SYMLINK     24
#define FS_READLINK    25
#define FS_IOCTL2      26

#define FS_POWEROFF    27              /* scePowerOffHandler(), not a server request */

/* sceIoctl() requests answered on the EE: the last completion on any descriptor */
#define FS_IOCTL_RESULT     2
#define FS_IOCTL_RESULT64   3

/* a slot of the descriptor table */
typedef struct {
	int fd;                     /* the descriptor on the IOP */
	int flag;                   /* open mode; 0 when the slot is free */
	int reserved[2];            /* unused, but part of the layout */
} fs_file;

/* fileio echoes these fields in the completion */
typedef struct {
	int sema;                   /* negated for SCE_NOWAIT */
	void *result;               /* caller's result, ignored for a negative sema */
	int rsize;                  /* bytes in the return value */
} fs_hdr;

/* fd is the IOP descriptor. The EE descriptor (slot) selects the file's message box. */
typedef struct {
	fs_hdr hdr;
	int fd;
	int slot;
} fs_close_pkt;

typedef struct {
	fs_hdr hdr;
	int flag;
	int mode;
	char name[FS_PATHMAX];
	int slot;
} fs_open_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	void *buf;
	int nbyte;
	int reserved;               /* unused, but part of the layout */
	int slot;
} fs_read_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	const void *buf;
	int nbyte;
	int head;                   /* bytes up to the first 16-byte boundary */
	u_char data[FS_WRITE_ALIGN];    /* sent inline */
	int slot;
} fs_write_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	int offset;
	int whence;
	int slot;
} fs_lseek_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	long offset;
	int whence;
	int slot;
} fs_lseek64_pkt;

typedef struct {
	fs_hdr hdr;
	int fd;
	int request;
	char arg[FS_ARGMAX];
	void *buf;
	unsigned int buflen;
	unsigned int arglen;
} fs_ioctl_pkt;

typedef struct {
	fs_hdr hdr;
	char name[FS_PATHMAX];
} fs_name_pkt;

typedef struct {
	fs_hdr hdr;
	int flag;
	char name[FS_PATHMAX];
} fs_mkdir_pkt;

typedef struct {
	fs_hdr hdr;
	struct sce_stat *buf;
	u_char name[FS_PATHMAX];
} fs_getstat_pkt;

typedef struct {
	fs_hdr hdr;
	void *device;
} fs_adddrv_pkt;

typedef struct {
	fs_hdr hdr;
	unsigned int cbit;
	struct sce_stat stat;
	u_char name[FS_PATHMAX];
} fs_chstat_pkt;

typedef struct {
	fs_hdr hdr;
	char oldname[FS_PATHMAX];
	char newname[FS_PATHMAX];
} fs_name2_pkt;

typedef struct {
	fs_hdr hdr;
	int reserved;               /* unused, but part of the layout */
	int flag;
	char name[FS_PATHMAX];
} fs_sync_pkt;

typedef struct {
	fs_hdr hdr;
	unsigned int bufsize;
	char *buf;
	char name[FS_PATHMAX];
} fs_readlink_pkt;

typedef struct {
	fs_hdr hdr;
	char name[FS_PATHMAX];
	char arg[FS_ARGMAX];
	int cmd;
	unsigned int arglen;
	void *buf;
	unsigned int buflen;
} fs_devctl_pkt;

typedef struct {
	fs_hdr hdr;
	char path[FS_PATHMAX];
	char blockdev[FS_PATHMAX];
	char arg[FS_ARGMAX];
	int arglen;
} fs_format_pkt;

typedef struct {
	fs_hdr hdr;
	char fsdev[FS_PATHMAX];
	char blockdev[FS_PATHMAX];
	char arg[FS_ARGMAX];
	int flag;
	int arglen;
} fs_mount_pkt;

typedef union {
	fs_hdr hdr;
	fs_open_pkt open;
	fs_close_pkt close;
	fs_read_pkt read;
	fs_write_pkt write;
	fs_lseek_pkt lseek;
	fs_lseek64_pkt lseek64;
	fs_ioctl_pkt ioctl;
	fs_name_pkt name;
	fs_mkdir_pkt mkdir;
	fs_getstat_pkt getstat;
	fs_adddrv_pkt adddrv;
	fs_chstat_pkt chstat;
	fs_name2_pkt name2;
	fs_sync_pkt sync;
	fs_format_pkt format;
	fs_mount_pkt mount;
	fs_readlink_pkt readlink;
	fs_devctl_pkt devctl;
} fs_packet;

/* the bytes of a read the server could not move by DMA (not 64-byte aligned) */
typedef struct {
	int head_size;              /* entire short read or bytes before DMA */
	int tail_size;              /* bytes after DMA */
	u_char *head_dest;
	u_char *tail_dest;
	u_char head[FS_READ_ALIGN];
	u_char tail[FS_READ_ALIGN];
} fs_read_tail;

/* the completion of a request, as the server writes it: the header, the
 * result, then what the request returns besides it */
typedef struct {
	int sema;
	int fno;
	void *result;
	int rsize;
} fs_reply_hdr;

typedef struct {
	int ret;
	fs_read_tail tail;
} fs_read_reply;

typedef struct {
	int ret;
	struct sce_dirent *dest;
	struct sce_dirent dirent;
} fs_dread_reply;

typedef struct {
	int ret;
	struct sce_stat *dest;
	struct sce_stat stat;
} fs_getstat_reply;

typedef struct {
	int ret;
	void *dest;
	unsigned int size;
	u_char buf[FS_ARGMAX];
} fs_buf_reply;

typedef struct {
	fs_reply_hdr hdr;
	union {
		int ret;
		long ret64;
		fs_read_reply read;
		fs_dread_reply dread;
		fs_getstat_reply getstat;
		fs_buf_reply buf;
	} u;
} fs_reply;

/* filled in by the completion command */
typedef struct {
	int result;
	int reserved[3];            /* unused, but part of the layout */
} fs_result;

typedef struct {
	long result;
	long reserved;              /* unused, but part of the layout */
} fs_result64;

typedef struct {
	void (*func)(void *arg);
	void *arg;
} fs_intr_data;

/* semaphores of the NOWAIT calls in progress, -1 in a free slot */
/* clang-format off */
volatile int _sceFs_q[FS_MAXFILES] = {
	-1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1,
};
/* clang-format on */
int _fs_init = 0;
int _fs_semid = -1;
int _fs_iob_semid = -1;
int _fs_fsq_semid = -1;
static fs_packet _send_data __attribute__((aligned(64)));
static u_int _rcv_data_rpc[16] __attribute__((aligned(64)));
static fs_reply _rcv_data_cmd __attribute__((aligned(64)));
static sceSifClientData _cd __attribute__((aligned(64)));
static char _fsversion[KLIB_VERSION_LEN];
static fs_file _iob[FS_MAXFILES] __attribute__((aligned(64)));
static fs_intr_data _sif_FsPoff_Data __attribute__((aligned(64)));
static int rcv_adr[1] __attribute__((aligned(64)));
static int *ip0;
static int _sif_FsRcv_Data[16] __attribute__((aligned(64)));

static void _sceFsIobSemaMK(void)
{
	struct SemaParam sp;

	if (_fs_iob_semid == -1) {
		sp.option = 0;
		sp.initCount = 1;
		sp.maxCount = 1;
		_fs_iob_semid = CreateSema(&sp);
		_fs_fsq_semid = CreateSema(&sp);
	}
}

static fs_file *new_iob(void)
{
	fs_file *f;

	_sceFsIobSemaMK();
	WaitSema(_fs_iob_semid);
	for (f = _iob; f < &_iob[FS_MAXFILES]; f++) {
		if (f->flag == 0) {
			f->flag = FS_RESERVED;
			SignalSema(_fs_iob_semid);
			return f;
		}
	}
	SignalSema(_fs_iob_semid);
	return 0;
}

static fs_file *get_iob(int fd)
{
	fs_file *f;

	_sceFsIobSemaMK();
	WaitSema(_fs_iob_semid);
	if (fd < 0 || fd >= FS_MAXFILES) {
		SignalSema(_fs_iob_semid);
		return 0;
	}
	f = &_iob[fd];
	SignalSema(_fs_iob_semid);
	return f;
}

/* Copies any returned data. A negative semaphore ID releases a queue slot
 * instead of delivering a result to the waiting thread. */
void _sceFs_Rcv_Intr(void *packet, void *data)
{
	int sema;
	int fno;
	void *result;
	int rsize;
	void *dest;
	unsigned int size;
	fs_read_tail *rd;
	u_char *out;
	int i;

	memcpy(&sema, UNCACHED(&_rcv_data_cmd.hdr.sema), sizeof(sema));
	memcpy(&fno, UNCACHED(&_rcv_data_cmd.hdr.fno), sizeof(fno));
	memcpy(&result, UNCACHED(&_rcv_data_cmd.hdr.result), sizeof(result));
	memcpy(&rsize, UNCACHED(&_rcv_data_cmd.hdr.rsize), sizeof(rsize));
	if (sema >= 0) {
		memcpy(result, UNCACHED(&_rcv_data_cmd.u.ret), rsize);
	}
	switch (fno) {
	case FS_READ:
		rd = UNCACHED(&_rcv_data_cmd.u.read.tail);
		if (rd->head_size > 0) {
			out = rd->head_dest;
			for (i = 0; i < rd->head_size; i++) {
				out[i] = rd->head[i];
			}
		}
		if (rd->tail_size > 0) {
			out = rd->tail_dest;
			for (i = 0; i < rd->tail_size; i++) {
				out[i] = rd->tail[i];
			}
		}
		break;
	case FS_DREAD:
		memcpy(&dest, UNCACHED(&_rcv_data_cmd.u.dread.dest), sizeof(dest));
		memcpy(dest, UNCACHED(&_rcv_data_cmd.u.dread.dirent), sizeof(struct sce_dirent));
		break;
	case FS_GETSTAT:
		memcpy(&dest, UNCACHED(&_rcv_data_cmd.u.getstat.dest), sizeof(dest));
		memcpy(dest, UNCACHED(&_rcv_data_cmd.u.getstat.stat), sizeof(struct sce_stat));
		break;
	case FS_DEVCTL:
	case FS_READLINK:
	case FS_IOCTL2:
		memcpy(&dest, UNCACHED(&_rcv_data_cmd.u.buf.dest), sizeof(dest));
		memcpy(&size, UNCACHED(&_rcv_data_cmd.u.buf.size), sizeof(size));
		if (size > FS_ARGMAX) {
			size = FS_ARGMAX;
		}
		memcpy(dest, UNCACHED(_rcv_data_cmd.u.buf.buf), size);
		break;
	}
	if (sema < 0) {
		sema = -sema;
		for (i = 0; i < FS_MAXFILES; i++) {
			if (_sceFs_q[i] == sema) {
				_sceFs_q[i] = -1;
				break;
			}
		}
	} else {
		iSignalSema(sema);
	}
}

static char *_fswildcard = "....";

static void _sceFsSemInit(void)
{
	struct SemaParam sp;

	if (_fs_semid == -1) {
		sp.option = 0;
		sp.initCount = 1;
		sp.maxCount = 1;
		_fs_semid = CreateSema(&sp);
	}
}

/* Serializes access to the RPC client and the shared request buffer. */
static int _sceFsWaitS(int fno)
{
	_sceFsSemInit();
	WaitSema(_fs_semid);
	return 0;
}

static void _sceFsSigSema(void)
{
	SignalSema(_fs_semid);
}

/* Installs the power button callback and returns its predecessor. */
int *scePowerOffHandler(void (*func)(void *arg), void *arg)
{
	fs_intr_data *intr = &_sif_FsPoff_Data;
	int *old;

	_sceFsWaitS(FS_POWEROFF);
	if (!_fs_init) {
		sceFsInit();
	}
	DI();
	old = (int *)intr->func;
	intr->arg = arg;
	intr->func = func;
	EI();
	_sceFsSigSema();
	return old;
}

static void _sceFs_Poff_Intr(void *packet, void *data)
{
	fs_intr_data *intr = data;

	if (intr->func) {
		intr->func(intr->arg);
	}
	ExitHandler();
}

/* Registers the EE completion buffer and retrieves the fileio version. */
int sceFsInit(void)
{
	fs_intr_data *intr = &_sif_FsPoff_Data;
	fs_file *f;
	int delay;

	sceSifInitRpc(0);
	intr->func = 0;
	intr->arg = 0;
	DI();
	sceSifAddCmdHandler(FS_END_CMD, _sceFs_Rcv_Intr, _sif_FsRcv_Data);
	sceSifAddCmdHandler(FS_INTR_CMD, _sceFs_Poff_Intr, intr);
	EI();
	while (1) {
		if (sceSifBindRpc(&_cd, FS_SERVER, 0) < 0) {
			return -1;
		}
		if (_cd.serve != 0) {
			break;
		}
		delay = SIF_RETRY_DELAY;
		while (delay--)
			;
	}
	_sceFsIobSemaMK();
	WaitSema(_fs_iob_semid);
	for (f = _iob; f < &_iob[FS_MAXFILES]; f++) {
		f->flag = 0;
	}
	SignalSema(_fs_iob_semid);
	rcv_adr[0] = (int)&_rcv_data_cmd;
	if (sceSifCallRpc(&_cd, FS_INIT, 0, rcv_adr, sizeof(rcv_adr), _rcv_data_rpc, sizeof(_fsversion), 0, 0) < 0) {
		return -SCE_ECALLMISS;
	}
	memcpy(_fsversion, UNCACHED(_rcv_data_rpc), sizeof(_fsversion));
	_fs_init = 1;
	return 0;
}

/* Returns nonzero if the versions differ and neither side supplies the wildcard. */
static int _fs_version(void)
{
	char *ver = KLIB_VERSION;
	int mismatch = 0;

	if (memcmp(_fsversion, ver, sizeof(_fsversion)) != 0
	    && memcmp(_fsversion, _fswildcard, sizeof(_fsversion)) != 0) {
		mismatch = memcmp(ver, _fswildcard, sizeof(_fsversion)) != 0;
	}
	return mismatch;
}

int sceFsReset(void)
{
	_fs_init = 0;
	memset(_fsversion, 0, sizeof(_fsversion));
	return 0;
}

#define FS_BEGIN(fno) { \
    _sceFsWaitS(fno); \
    if (!_fs_init) { \
        sceFsInit(); \
    } \
}

#define FS_INIT_REQUEST(pkt, sp, sema_id, res) { \
    (sp).maxCount = 1; \
    (sp).initCount = 0; \
    (sp).option = 0; \
    (sema_id) = CreateSema(&(sp)); \
    (pkt)->hdr.sema = (sema_id); \
    (pkt)->hdr.result = &(res); \
    (pkt)->hdr.rsize = sizeof((res).result); \
}

#define FS_QUEUE_NOWAIT(pkt, flag, i) { \
    if ((flag) & SCE_NOWAIT) { \
        WaitSema(_fs_fsq_semid); \
        for (i = 0; i < FS_MAXFILES; i++) { \
            if (_sceFs_q[i] == -1) { \
                _sceFs_q[i] = (pkt)->hdr.sema; /* NOTE: bug: a failed RPC leaves the slot busy */ \
                (pkt)->hdr.sema = -(pkt)->hdr.sema; \
                break; \
            } \
        } \
        SignalSema(_fs_fsq_semid); /* NOTE: bug: a full queue leaves the caller's stack as the target */ \
    } \
}

#define FS_CHECK_FD(f) { \
    if (!_fs_init) { \
        _sceFsSigSema(); \
        return -1; \
    } \
    if ((f) == 0 || (f)->flag == 0) { \
        _sceFsSigSema(); \
        return -SCE_EBADF; \
    } \
}

#define FS_RPC(fno, size) sceSifCallRpc(&_cd, (fno), 0, &_send_data, (size), _rcv_data_rpc, sizeof(int), 0, 0)

#define FS_CHECK_REPLY(status, sema, error) { \
    (status) = *(int *)UNCACHED(_rcv_data_rpc); \
    _sceFsSigSema(); \
    if ((status) == 0) { /* NOTE: bug: fileio returns -1 on failure, leaving waiters blocked */ \
        DeleteSema(sema); \
        return (error); \
    } \
}

#define FS_SUBMIT(fno, size, status, sema) { \
    if (FS_RPC(fno, size) < 0) { \
        DeleteSema(sema); \
        _sceFsSigSema(); \
        return -EAGAIN; \
    } \
    FS_CHECK_REPLY(status, sema, -EAGAIN); \
}

#define FS_WAIT_RESULT(sema) { \
    WaitSema(sema); \
    DeleteSema(sema); \
}

/* Returns the index of the terminating null in i. */
#define FS_COPY_PATH(dst, src, i) { \
    for (i = 0; i < FS_PATHMAX; i++) { \
        if (((dst)[i] = (src)[i]) == 0) { \
            break; \
        } \
    } \
    if (i == FS_PATHMAX) { \
        (dst)[FS_PATHMAX - 1] = 0; \
        i = FS_PATHMAX - 1; \
    } \
}

/* Requests ending in a path need only include its bytes through the null. */
#define FS_PATH_SIZE(pkt, len) (sizeof(*(pkt)) - FS_PATHMAX + (len) + 1)

int sceOpen(const char *filename, int flag, ...)
{
	fs_open_pkt *pkt = &_send_data.open;
	struct SemaParam sp;
	fs_result res;
	va_list ap;
	fs_file *f;
	int mode;
	int sema;
	int i;
	int r;

	FS_BEGIN(FS_OPEN);
	if (_fs_version()) {
		_sceFsSigSema();
		return -SCE_EVERSIONMISS;
	}
	f = new_iob();
	if (f == 0) {
		_sceFsSigSema();
		return -SCE_ENODEV;     /* NOTE: bug: SCE_EMFILE is meant */
	}
	va_start(ap, flag);
	mode = va_arg(ap, int); /* read even when the caller omits the mode */
	va_end(ap);
	FS_COPY_PATH(pkt->name, filename, i);
	pkt->flag = flag & ~FS_EE_FLAGS;
	pkt->mode = mode;
	pkt->slot = f - _iob;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	if (FS_RPC(FS_OPEN, sizeof(*pkt)) < 0) {
		DeleteSema(sema);
		_sceFsSigSema();
		return -EAGAIN; /* NOTE: bug: the reserved slot is lost */
	}
	FS_CHECK_REPLY(r, sema, -EAGAIN);
	FS_WAIT_RESULT(sema);
	if (res.result < 0) {
		WaitSema(_fs_iob_semid);
		f->flag = 0;
		SignalSema(_fs_iob_semid);
		return res.result;
	}
	WaitSema(_fs_iob_semid);
	f->fd = res.result;
	f->flag |= flag;
	r = f - _iob;
	SignalSema(_fs_iob_semid);
	return r;
}

int sceClose(int fd)
{
	fs_close_pkt *pkt = &_send_data.close;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int accepted;

	_sceFsWaitS(FS_CLOSE);
	FS_CHECK_FD(f);
	pkt->fd = f->fd;
	pkt->slot = f - _iob;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	if (FS_RPC(FS_CLOSE, sizeof(*pkt)) < 0) {
		DeleteSema(sema);
		_sceFsSigSema();
		return -EAGAIN;
	}
	f->flag = 0; /* releases the descriptor before checking the reply */
	FS_CHECK_REPLY(accepted, sema, -EAGAIN);
	FS_WAIT_RESULT(sema);
	if (res.result < 0) {
		return res.result;
	}
	return 0;
}

int sceLseek(int fd, int offset, int where)
{
	fs_lseek_pkt *pkt = &_send_data.lseek;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int flag;
	int i;
	int accepted;

	_sceFsWaitS(FS_LSEEK);
	FS_CHECK_FD(f);
	flag = f->flag;
	pkt->fd = f->fd;
	pkt->offset = offset;
	pkt->whence = where;
	pkt->slot = f - _iob;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_QUEUE_NOWAIT(pkt, flag, i);
	FS_SUBMIT(FS_LSEEK, sizeof(*pkt), accepted, sema);
	if (flag & SCE_NOWAIT) {
		DeleteSema(sema);
		return 0;
	}
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceRead(int fd, void *buf, int nbyte)
{
	fs_read_pkt *pkt = &_send_data.read;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int flag;
	int i;
	int accepted;

	_sceFsWaitS(FS_READ);
	FS_CHECK_FD(f);
	flag = f->flag;
	pkt->fd = f->fd;
	pkt->buf = buf;
	pkt->nbyte = nbyte;
	pkt->slot = f - _iob;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_QUEUE_NOWAIT(pkt, flag, i);
	if (!(flag & SCE_NOWBDC)) {
		sceSifWriteBackDCache(buf, nbyte);
	}
	sceSifWriteBackDCache(&_rcv_data_cmd, sizeof(fs_reply_hdr) + sizeof(fs_read_reply));
	sceSifWriteBackDCache(pkt, sizeof(*pkt));
	FS_SUBMIT(FS_READ, sizeof(*pkt), accepted, sema);
	if (flag & SCE_NOWAIT) {
		DeleteSema(sema);
		return 0;
	}
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceWrite(int fd, const void *buf, int nbyte)
{
	fs_write_pkt *pkt = &_send_data.write;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int flag;
	int head;
	int i;
	int accepted;
	int j;

	_sceFsWaitS(FS_WRITE);
	FS_CHECK_FD(f);
	flag = f->flag;
	pkt->fd = f->fd;
	pkt->nbyte = nbyte;
	pkt->buf = buf;
	pkt->slot = f - _iob;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_QUEUE_NOWAIT(pkt, flag, i);
	if (((u_int)buf & (FS_WRITE_ALIGN - 1)) == 0) {
		head = 0;
	} else {
		head = ((u_int)buf >> FS_WRITE_SHIFT << FS_WRITE_SHIFT) + FS_WRITE_ALIGN - (u_int)buf;
	}
	if (nbyte < head) {
		head = nbyte;
	}
	if (!(flag & SCE_NOWBDC)) {
		sceSifWriteBackDCache((void *)buf, nbyte);
	}
	pkt->head = head;
	buf = UNCACHED(buf);
	for (j = 0; j < head; j++) {
		pkt->data[j] = ((u_char *)buf)[j];
	}
	FS_SUBMIT(FS_WRITE, sizeof(*pkt), accepted, sema);
	if (flag & SCE_NOWAIT) {
		DeleteSema(sema);
		return 0;
	}
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceIoctl(int fd, int req, void *arg)
{
	fs_ioctl_pkt *pkt = &_send_data.ioctl;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int ret = 1; /* redundant as written */
	int accepted;

	_sceFsWaitS(FS_IOCTL);
	ip0 = arg;
	if (!_fs_init) {
		sceFsInit();
	}
	if (f == 0 || f->flag == 0) {
		_sceFsSigSema();
		return -SCE_EBADF;
	}
	pkt->buf = 0;
	pkt->buflen = 0;
	switch (req) {
	case SCE_FS_EXECUTING:
		WaitSema(_fs_fsq_semid);
		for (i = 0; i < FS_MAXFILES; i++) {
			if (_sceFs_q[i] != -1) {
				break;
			}
		}
		if (i == FS_MAXFILES) {
			*ip0 = 0;
		} else {
			*ip0 = 1;
		}
		SignalSema(_fs_fsq_semid);
		_sceFsSigSema();
		return 0;
	case FS_IOCTL_RESULT:
		*(int *)arg = *(int *)UNCACHED(&_rcv_data_cmd.u.ret);
		_sceFsSigSema();
		return 0;
	case FS_IOCTL_RESULT64:
		*(long *)arg = *(long *)UNCACHED(&_rcv_data_cmd.u.ret64);
		_sceFsSigSema();
		return 0;
	}
	pkt->fd = f->fd;
	pkt->request = req;
	if (arg == 0) {
		pkt->arglen = 0;
	} else {
		pkt->arglen = FS_ARGMAX;
		memcpy(pkt->arg, arg, FS_ARGMAX);
	}
	FS_INIT_REQUEST(pkt, sp, sema, res);
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	ret = FS_RPC(FS_IOCTL, sizeof(*pkt));
	if (ret < 0) {
		DeleteSema(sema);
		_sceFsSigSema();
		return -EAGAIN;
	}
	FS_CHECK_REPLY(accepted, sema, -EAGAIN);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceIoctl2(int fd, int request, void *argp, unsigned int arglen, void *bufp, unsigned int buflen)
{
	fs_ioctl_pkt *pkt = &_send_data.ioctl;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int accepted;

	FS_BEGIN(FS_IOCTL2);
	if (f == 0 || f->flag == 0) {
		_sceFsSigSema();
		return -SCE_EBADF;
	}
	if (arglen > FS_ARGMAX || buflen > FS_ARGMAX) {
		return -SCE_EINVAL; /* NOTE: bug: leaves _fs_semid locked */
	}
	if (argp == 0) {
		pkt->arglen = 0; /* redundant as written */
	} else {
		memcpy(pkt->arg, argp, arglen);
	}
	pkt->fd = f->fd;
	pkt->request = request;
	pkt->arglen = arglen;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	pkt->buf = bufp;
	pkt->buflen = buflen;
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	FS_SUBMIT(FS_IOCTL2, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

/* Sends a request whose only argument is a path. */
static int _sceCallCode(const char *name, int fno)
{
	fs_name_pkt *pkt = &_send_data.name;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(fno);
	FS_COPY_PATH(pkt->name, name, i);
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_SUBMIT(fno, FS_PATH_SIZE(pkt, i), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceRemove(const char *filename)
{
	return _sceCallCode(filename, FS_REMOVE);
}

int sceMkdir(const char *dirname, int flag)
{
	fs_mkdir_pkt *pkt = &_send_data.mkdir;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_MKDIR);
	FS_COPY_PATH(pkt->name, dirname, i);
	pkt->flag = flag;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_SUBMIT(FS_MKDIR, FS_PATH_SIZE(pkt, i), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceRmdir(const char *dirname)
{
	return _sceCallCode(dirname, FS_RMDIR);
}

int sceFormat(const char *path, const char *blkdevname, void *arg, int arglen)
{
	fs_format_pkt *pkt = &_send_data.format;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_FORMAT);
	FS_COPY_PATH(pkt->path, path, i);
	if (blkdevname == 0) {
		pkt->blockdev[0] = 0;
	} else {
		FS_COPY_PATH(pkt->blockdev, blkdevname, i);
	}
	if (arglen > FS_ARGMAX) {
		_sceFsSigSema();
		return -E2BIG;
	}
	for (i = 0; i < arglen; i++) {
		pkt->arg[i] = ((char *)arg)[i];
	}
	pkt->arglen = arglen;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	FS_SUBMIT(FS_FORMAT, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceAddDrv(void *device)
{
	fs_adddrv_pkt *pkt = &_send_data.adddrv;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int accepted;

	FS_BEGIN(FS_ADDDRV);
	pkt->device = device;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	if (FS_RPC(FS_ADDDRV, sizeof(*pkt)) < 0) {
		DeleteSema(sema);
		_sceFsSigSema();
		return -1;
	}
	FS_CHECK_REPLY(accepted, sema, -1);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceDelDrv(const char *name)
{
	return _sceCallCode(name, FS_DELDRV);
}

int sceDopen(const char *dirname)
{
	fs_file *f;
	int fd;

	FS_BEGIN(FS_DOPEN);
	_sceFsSigSema();
	f = new_iob();
	if (f == 0) {
		return -SCE_ENODEV;     /* NOTE: bug: SCE_EMFILE is meant */
	}
	fd = _sceCallCode(dirname, FS_DOPEN);
	if (fd < 0) {
		WaitSema(_fs_iob_semid);
		f->flag = 0;
		SignalSema(_fs_iob_semid);
		return fd;
	}
	WaitSema(_fs_iob_semid);
	f->fd = fd;
	fd = f - _iob;
	SignalSema(_fs_iob_semid);
	return fd;
}

int sceDclose(int fd)
{
	fs_close_pkt *pkt = &_send_data.close;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int accepted;

	_sceFsWaitS(FS_DCLOSE);
	FS_CHECK_FD(f);
	pkt->fd = f->fd;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	if (FS_RPC(FS_DCLOSE, sizeof(*pkt)) < 0) {
		DeleteSema(sema);
		_sceFsSigSema();
		return -EAGAIN;
	}
	f->flag = 0; /* releases the descriptor before checking the reply */
	FS_CHECK_REPLY(accepted, sema, -EAGAIN);
	FS_WAIT_RESULT(sema);
	if (res.result < 0) {
		return res.result;
	}
	return 0;
}

int sceDread(int fd, struct sce_dirent *buf)
{
	fs_read_pkt *pkt = &_send_data.read;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result res;
	int sema;
	int accepted;

	_sceFsWaitS(FS_DREAD);
	FS_CHECK_FD(f);
	pkt->fd = f->fd;
	pkt->buf = buf;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	if (FS_RPC(FS_DREAD, sizeof(*pkt)) < 0) {
		WaitSema(sema);         /* NOTE: bug: never signalled; DeleteSema is meant */
		_sceFsSigSema();
		return -EAGAIN;
	}
	FS_CHECK_REPLY(accepted, sema, -EAGAIN);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceGetstat(const char *name, struct sce_stat *buf)
{
	fs_getstat_pkt *pkt = &_send_data.getstat;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_GETSTAT);
	FS_COPY_PATH(pkt->name, name, i);
	pkt->buf = buf;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_SUBMIT(FS_GETSTAT, FS_PATH_SIZE(pkt, i), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceChstat(const char *name, struct sce_stat *buf, unsigned int cbit)
{
	fs_chstat_pkt *pkt = &_send_data.chstat;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_CHSTAT);
	FS_COPY_PATH(pkt->name, name, i);
	pkt->stat = *buf;
	pkt->cbit = cbit;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	FS_SUBMIT(FS_CHSTAT, FS_PATH_SIZE(pkt, i), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceRename(const char *oldname, const char *newname)
{
	fs_name2_pkt *pkt = &_send_data.name2;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_RENAME);
	FS_COPY_PATH(pkt->oldname, oldname, i);
	FS_COPY_PATH(pkt->newname, newname, i);
	FS_INIT_REQUEST(pkt, sp, sema, res);
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	FS_SUBMIT(FS_RENAME, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceChdir(const char *name)
{
	return _sceCallCode(name, FS_CHDIR);
}

int sceSync(const char *path, int flag)
{
	fs_sync_pkt *pkt = &_send_data.sync;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_SYNC);
	FS_COPY_PATH(pkt->name, path, i);
	pkt->flag = flag;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_SUBMIT(FS_SYNC, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceMount(const char *fsdevname, const char *blkdevname, int flag, void *arg, int arglen)
{
	fs_mount_pkt *pkt = &_send_data.mount;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_MOUNT);
	FS_COPY_PATH(pkt->fsdev, fsdevname, i);
	FS_COPY_PATH(pkt->blockdev, blkdevname, i);
	if (arglen > FS_ARGMAX) {
		_sceFsSigSema();
		return -E2BIG;
	}
	for (i = 0; i < arglen; i++) {
		pkt->arg[i] = ((char *)arg)[i];
	}
	pkt->arglen = arglen;
	pkt->flag = flag;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	FS_SUBMIT(FS_MOUNT, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceUmount(const char *name)
{
	return _sceCallCode(name, FS_UMOUNT);
}

long sceLseek64(int fd, long offset, int whence)
{
	fs_lseek64_pkt *pkt = &_send_data.lseek64;
	fs_file *f = get_iob(fd);
	struct SemaParam sp;
	fs_result64 res;
	int sema;
	int flag;
	int i;
	int accepted;

	_sceFsWaitS(FS_LSEEK64);
	FS_CHECK_FD(f);
	flag = f->flag;
	pkt->fd = f->fd;
	pkt->offset = offset;
	pkt->whence = whence;
	pkt->slot = f - _iob;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_QUEUE_NOWAIT(pkt, flag, i);
	FS_SUBMIT(FS_LSEEK64, sizeof(*pkt), accepted, sema);
	if (flag & SCE_NOWAIT) {
		DeleteSema(sema);
		return 0;
	}
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceDevctl(const char *devname, int cmd, void *arg, unsigned int arglen, void *bufp, unsigned int buflen)
{
	fs_devctl_pkt *pkt = &_send_data.devctl;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_DEVCTL);
	FS_COPY_PATH(pkt->name, devname, i);
	if (arglen > FS_ARGMAX || buflen > FS_ARGMAX) {
		return -SCE_EINVAL; /* NOTE: bug: leaves _fs_semid locked */
	}
	for (i = 0; i < arglen; i++) {
		pkt->arg[i] = ((char *)arg)[i];
	}
	pkt->arglen = arglen;
	pkt->cmd = cmd;
	FS_INIT_REQUEST(pkt, sp, sema, res);
	pkt->buf = bufp;
	pkt->buflen = buflen;
	sceSifWriteBackDCache(&_send_data, sizeof(*pkt));
	FS_SUBMIT(FS_DEVCTL, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceSymlink(const char *existing, const char *newname)
{
	fs_name2_pkt *pkt = &_send_data.name2;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_RENAME); /* _sceFsWaitS ignores the request number */
	FS_COPY_PATH(pkt->oldname, existing, i);
	FS_COPY_PATH(pkt->newname, newname, i);
	FS_INIT_REQUEST(pkt, sp, sema, res);
	FS_SUBMIT(FS_SYMLINK, sizeof(*pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}

int sceReadlink(const char *path, char *buf, unsigned int bufsize)
{
	fs_readlink_pkt *pkt = &_send_data.readlink;
	struct SemaParam sp;
	fs_result res;
	int sema;
	int i;
	int accepted;

	FS_BEGIN(FS_RENAME); /* _sceFsWaitS ignores the request number */
	FS_COPY_PATH(pkt->name, path, i);
	if (bufsize >= FS_PATHMAX) {
		bufsize = FS_PATHMAX - 1;
	}
	pkt->buf = buf;
	pkt->bufsize = bufsize;
	sceSifWriteBackDCache(buf, bufsize);
	FS_INIT_REQUEST(pkt, sp, sema, res);
	/* Sends the two-path packet length, including bytes beyond the readlink request. */
	FS_SUBMIT(FS_READLINK, sizeof(fs_name2_pkt), accepted, sema);
	FS_WAIT_RESULT(sema);
	return res.result;
}
