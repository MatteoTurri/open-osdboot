/*
 * The device "mc" of ioman: the file calls on mc0: and mc1: go to the calls
 * of the library, one at a time, on the card the unit of the file names.
 */

#include <kernel.h>
#include <kerror.h>
#include <errno.h>
#include <sysclib.h>
#include <modload.h>
#include "mcman_internal.h"

/* the card of the call being served: the unit of its file */
static struct {
	int port;
	int slot;
} mcman_mc;

/* held by each call of the device */
static int mcman_io_sema;

static int mc_init(iop_device_t *dev);
static int mc_deinit(iop_device_t *dev);
static int mc_format(iop_file_t *f, const char *dev, const char *blockdev, void *arg, int arglen);
static int mc_open(iop_file_t *f, const char *name, int flags, int mode);
static int mc_close(iop_file_t *f);
static int mc_read(iop_file_t *f, void *buf, int size);
static int mc_write(iop_file_t *f, void *buf, int size);
static int mc_lseek(iop_file_t *f, int offset, int whence);
static int mc_ioctl(iop_file_t *f, int cmd, void *param);
static int mc_remove(iop_file_t *f, const char *name);
static int mc_mkdir(iop_file_t *f, const char *path, int mode);
static int mc_rmdir(iop_file_t *f, const char *path);
static int mc_dopen(iop_file_t *f, const char *path);
static int mc_dclose(iop_file_t *f);
static int mc_dread(iop_file_t *f, void *buf);
static int mc_getstat(iop_file_t *f, const char *name, void *stat);
static int mc_chstat(iop_file_t *f, const char *name, struct stat *stat, u_int mask);
static int mc_rename(iop_file_t *f, const char *old, const char *new);
static int mc_devctl(iop_file_t *f, const char *name, int cmd, void *arg, u_int arglen, void *buf, u_int buflen);
static int mc_nulldev(void);

#define NULLDEV     ((void *)mc_nulldev)

static iop_device_ops_t mcman_mcops = {
	mc_init,
	mc_deinit,
	mc_format,
	mc_open,
	mc_close,
	mc_read,
	mc_write,
	mc_lseek,
	mc_ioctl,
	mc_remove,
	mc_mkdir,
	mc_rmdir,
	mc_dopen,
	mc_dclose,
	mc_dread,
	mc_getstat,
	(int (*)(iop_file_t *, const char *, void *, u_int))mc_chstat,
	mc_rename,
	NULLDEV,                /* chdir */
	NULLDEV,                /* sync */
	NULLDEV,                /* mount */
	NULLDEV,                /* umount */
	NULLDEV,                /* lseek64 */
	mc_devctl,
	NULLDEV,                /* symlink */
	NULLDEV,                /* readlink */
	NULLDEV,                /* ioctl2 */
};

static iop_device_t mcman_mcdev = { "mc", IOP_DT_FS | IOP_DT_FSEXT, 1, "Memory Card", &mcman_mcops };

/* the devctl calls of the device */
#define MC_DEVCTL_CLUSTERSIZE   0x5001  /* the bytes of an allocation unit of the card */
#define MC_DEVCTL_FREECLUSTERS  0x5002  /* the free ones */

static int mc_init(iop_device_t *dev)
{
	return 0;
}

static int mc_nulldev(void)
{
	return -EUNSUP;
}

int McGetIoSema(void)
{
	return mcman_io_sema;
}

/* Turns a result of the library into an error number of ioman. */
static int mcman_ioerrcode(int errcode)
{
	if (errcode >= 0)
		return errcode;

	switch (errcode) {
	case sceMcResNoFormat:
		return -EFORMAT;
	case sceMcResFullDevice:
		return -ENOSPC;
	case sceMcResNoEntry:
		return -ENOENT;
	case sceMcResDeniedPermit:
		return -EACCES;
	case sceMcResNotEmpty:
		return -EEXIST;
	case sceMcResUpLimitHandle:
		return -EMFILE;
	case sceMcResFailReplace:
		return -EIO;
	default:
		return -ENXIO;
	}
}

/*
 * The check modload makes of the path of a KELF it loads: 1 for a path on
 * this device, with the port and the slot of its card ("mc0:" is port 2,
 * slot 0); 0 for another device.
 */
static int mcman_modloadcb(const char *path, int *port, int *slot)
{
	int upos, m;

	if (*path == ' ') {
		do
			path++;
		while (*path == ' ');
	}

	if ((char)(path[0] | 0x20) != mcman_mcdev.name[0])
		return 0;
	if ((char)(path[1] | 0x20) != mcman_mcdev.name[1])
		return 0;

	if (strlen(path) < 2) /* redundant as written */
		return 0;

	upos = mcman_chrpos(path, ':');
	if (upos < 0)
		upos = strlen(path);

	upos--;
	if (port != NULL) {
		if ((u_int)((u_char)path[upos] - '0') < 10) {
			*port = path[upos] - '0';
			upos--;
		} else {
			*port = 0;
		}
		*port += MC_FIRST_PORT;
	}

	if (slot != NULL) {
		*slot = 0;
		for (m = 1; (u_int)((u_char)path[upos] - '0') < 10; m *= 10) {
			*slot += m * (path[upos] - '0');
			upos--;
		}
	}

	return 1;
}

/* The low nibble selects the port. The remaining digits encode the slot. */
static void mcman_unit2card(u_int unit)
{
	u_int mask = 0xf0000000;

	while ((unit & mask) == 0) {
		mask >>= 4;
		if (mask < 0x10)
			break;
	}

	mcman_mc.port = unit & 0xf;
	if (mask >= 0xf) {    /* NOTE: bug: every unit selects slot zero */
		mcman_mc.slot = 0;
		return;
	}

	for (mcman_mc.slot = 0; mask != 0; mask >>= 4)    /* redundant as written */
		mcman_mc.slot = mcman_mc.slot * 10 + (unit & mask) / (mask & (mask >> 3));
}

#define MC_LOCK_CARD(file, result) { \
	WaitSema(mcman_io_sema); \
	mcman_unit2card((file)->unit); \
	result = McDetectCard2(mcman_mc.port, mcman_mc.slot); \
	if (result < sceMcResChangedCard) { \
		SignalSema(mcman_io_sema); \
		return mcman_ioerrcode(result); \
	} \
}

int mcman_initdev(void)
{
	struct SemaParam sema;

	SetCheckKelfPathCallback(mcman_modloadcb);

	DelDrv(mcman_mcdev.name);
	if (AddDrv(&mcman_mcdev) != 0) {
		McCloseAll();
		return 1;
	}

	sema.attr = SA_THPRI;
	sema.initCount = 1;
	sema.maxCount = 1;
	sema.option = 0;
	mcman_io_sema = CreateSema(&sema); /* NOTE: bug: initialization succeeds even if semaphore creation fails */
	return 0;
}

int mcman_deinitdev(void)
{
	int sema, r;

	WaitSema(mcman_io_sema);
	sema = mcman_io_sema;
	mcman_io_sema = 0;
	r = DeleteSema(sema);
	DelDrv(mcman_mcdev.name);

	return r == KE_OK || r == KE_UNKNOWN_SEMID;
}

static int mc_deinit(iop_device_t *dev)
{
	DeleteSema(mcman_io_sema);
	McCloseAll();
	return 0;
}

static int mc_open(iop_file_t *f, const char *name, int flags, int mode)
{
	int r;

	WaitSema(mcman_io_sema);
	mcman_unit2card(f->unit);

	r = McDetectCard2(mcman_mc.port, mcman_mc.slot);
	if (r >= sceMcResChangedCard) {
		r = McOpen(mcman_mc.port, mcman_mc.slot, name, flags);
		if (r >= 0)
			f->privdata = (void *)r;
	}

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_close(iop_file_t *f)
{
	int r;

	WaitSema(mcman_io_sema);
	r = McClose((int)f->privdata);
	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_lseek(iop_file_t *f, int offset, int whence)
{
	int r;

	WaitSema(mcman_io_sema);
	r = McSeek((int)f->privdata, offset, whence);
	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_read(iop_file_t *f, void *buf, int size)
{
	int r;

	WaitSema(mcman_io_sema);
	r = McRead((int)f->privdata, buf, size);
	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_write(iop_file_t *f, void *buf, int size)
{
	int r;

	WaitSema(mcman_io_sema);
	r = McWrite((int)f->privdata, buf, size);
	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_format(iop_file_t *f, const char *dev, const char *blockdev, void *arg, int arglen)
{
	int r;

	WaitSema(mcman_io_sema);
	mcman_unit2card(f->unit);

	r = McDetectCard2(mcman_mc.port, mcman_mc.slot);
	if (r < sceMcResNoFormat) {
		SignalSema(mcman_io_sema);
		return mcman_ioerrcode(r);
	}
	r = McFormat(mcman_mc.port, mcman_mc.slot);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_remove(iop_file_t *f, const char *name)
{
	int r;

	MC_LOCK_CARD(f, r);
	r = McDelete(mcman_mc.port, mcman_mc.slot, name, 0);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_mkdir(iop_file_t *f, const char *path, int mode)
{
	int r;

	MC_LOCK_CARD(f, r);
	r = McOpen(mcman_mc.port, mcman_mc.slot, path, sceMcFileCreateDir);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_rmdir(iop_file_t *f, const char *path)
{
	int r;

	MC_LOCK_CARD(f, r);
	r = McDelete(mcman_mc.port, mcman_mc.slot, path, 0);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_dopen(iop_file_t *f, const char *path)
{
	int r;

	WaitSema(mcman_io_sema);
	mcman_unit2card(f->unit);

	r = McDetectCard2(mcman_mc.port, mcman_mc.slot);
	if (r >= sceMcResChangedCard) {
		r = McOpen(mcman_mc.port, mcman_mc.slot, path, 0);
		if (r >= 0)
			f->privdata = (void *)r;
	}

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_dclose(iop_file_t *f)
{
	int r;

	WaitSema(mcman_io_sema);
	r = McClose((int)f->privdata);
	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_dread(iop_file_t *f, void *buf)
{
	int r;

	WaitSema(mcman_io_sema);
	r = mcman_dread((int)f->privdata, buf);
	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_getstat(iop_file_t *f, const char *name, void *stat)
{
	int r;

	MC_LOCK_CARD(f, r);
	r = mcman_getstat(mcman_mc.port, mcman_mc.slot, name, stat);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_chstat(iop_file_t *f, const char *name, struct stat *stat, u_int mask)
{
	sceMcTblGetDir info;
	int r, flags;

	MC_LOCK_CARD(f, r);

	flags = 0;

	if (mask & FIO_CST_ATTR) {
		flags |= MC_INFO_RESERVE2;
		info.Reserve2 = stat->st_attr;
	}

	if (mask & FIO_CST_MODE) { /* NOTE: bug: AttrFile is read before initialization */
		flags |= MC_INFO_MODE;
		if (stat->st_mode & SCE_STM_R)
			info.AttrFile |= sceMcFileAttrReadable;
		else
			info.AttrFile &= ~sceMcFileAttrReadable;
		if (stat->st_mode & SCE_STM_W)
			info.AttrFile |= sceMcFileAttrWriteable;
		else
			info.AttrFile &= ~sceMcFileAttrWriteable;
		if (stat->st_mode & SCE_STM_X)
			info.AttrFile |= sceMcFileAttrExecutable;
		else
			info.AttrFile &= ~sceMcFileAttrExecutable;
		if (stat->st_mode & SCE_STM_C)
			info.AttrFile |= sceMcFileAttrDupProhibit;
		else
			info.AttrFile &= ~sceMcFileAttrDupProhibit;
		if (stat->st_mode & sceMcFileAttrPS1)
			info.AttrFile |= sceMcFileAttrPS1;
		else
			info.AttrFile &= ~sceMcFileAttrPS1;
		if (stat->st_mode & sceMcFileAttrPDAExec)
			info.AttrFile |= sceMcFileAttrPDAExec;
		else
			info.AttrFile &= ~sceMcFileAttrPDAExec;
	}

	if (mask & FIO_CST_CT) {
		memcpy(&info._Create, stat->st_ctime, sizeof(sceMcStDateTime));
		flags |= sceMcFileInfoCreate;
	}

	if (mask & FIO_CST_MT) {
		memcpy(&info._Modify, stat->st_mtime, sizeof(sceMcStDateTime));
		flags |= sceMcFileInfoModify;
	}

	r = McSetFileInfo(mcman_mc.port, mcman_mc.slot, name, &info, flags);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_rename(iop_file_t *f, const char *old, const char *new)
{
	int r;

	MC_LOCK_CARD(f, r);
	r = McRename(mcman_mc.port, mcman_mc.slot, old, new);

	SignalSema(mcman_io_sema);
	return mcman_ioerrcode(r);
}

static int mc_devctl(iop_file_t *f, const char *name, int cmd, void *arg, u_int arglen, void *buf, u_int buflen)
{
	int r, type;

	MC_LOCK_CARD(f, r);

	type = McGetMcType(mcman_mc.port, mcman_mc.slot);
	switch (cmd) {
	case MC_DEVCTL_CLUSTERSIZE:
		if (type == sceMcTypePS2)
			r = MCMAN_CLUSTERSIZE;
		if (type == sceMcTypePS1 || type == sceMcTypePDA)
			r = PS1_BLOCKSIZE;
		break;
	case MC_DEVCTL_FREECLUSTERS:
		r = McGetFreeClusters(mcman_mc.port, mcman_mc.slot);
		break;
	default:
		r = -EINVAL;
		break;
	}

	SignalSema(mcman_io_sema);
	if (r < 0)
		return -EINVAL;
	return r;
}

static int mc_ioctl(iop_file_t *f, int cmd, void *param)
{
	WaitSema(mcman_io_sema); /* NOTE: bug: the semaphore is never signalled again */
	return 0;
}
