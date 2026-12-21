/*
 * File access for the boot devices. On the HDD, "hda<n>:" and "hdb<n>:"
 * select the ext2 partition __linux.<n> on the first or second drive.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <eekernel.h>
#include <sifdev.h>
#include <libcdvd.h>
#include "fio.h"
#include "ext2.h"
#include "boot/dbg.h"
#include "boot/util.h"

#ifdef FIO_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define MIN(a, b) ((a) < (b) ? (a) : (b))

struct fio_dev {
	const char *name;
	int dev;
	int shift;      /* bit position of the numeric suffix */
	int mask;       /* bits fixed by the device name */
};

static int fio_initialized = 0;

static struct fio_dev fio_devs[] = {
	{ "cdrom", FIO_CDROM, FIO_UNIT_SHIFT, FIO_DEVMASK },
	{ "mc", FIO_MC, FIO_UNIT_SHIFT, FIO_DEVMASK },
	{ "host", FIO_HOST, FIO_UNIT_SHIFT, FIO_DEVMASK },
	{ "hda", FIO_HDD_DEV(0, 0), 0, FIO_DEVUNITMASK },
	{ "hdb", FIO_HDD_DEV(1, 0), 0, FIO_DEVUNITMASK },
	{ "mem", FIO_MEM, FIO_UNIT_SHIFT, FIO_DEVMASK },
	{ "pfs", FIO_PFS, FIO_UNIT_SHIFT, FIO_DEVMASK },
};

static int fio_sema;
static FIO fio_files[FIO_MAXFILES];

static int fio_lseek_unlocked(FIO *fp, int offset, int whence);
static int fio_hdd_read(FIO *fp, void *buf, int len);

static void fio_init(void)
{
	struct SemaParam sp;
	int i;

	if (fio_initialized) {
		return;
	}
	fio_initialized = 1;
	sp.maxCount = 1;
	sp.initCount = 0;
	sp.option = 0;
	fio_sema = CreateSema(&sp);
	SignalSema(fio_sema);
	for (i = 0; i < FIO_MAXFILES; i++) {
		fio_files[i].dev = 0;
	}
}

/* Splits off the device prefix. A missing number means zero. Without a
   recognized prefix, returns 0 and leaves the whole path on device def. */
int fio_parsedev(const char *path, const char **rest, int *dev, int def)
{
	int i;
	const char *p;

	for (i = 0; i < ARRAY_COUNT(fio_devs); i++) {
		if (strncasecmp(path, fio_devs[i].name, strlen(fio_devs[i].name)) != 0) {
			continue;
		}
		for (p = path + strlen(fio_devs[i].name); *p >= '0' && *p <= '9'; p++) {
		}
		if (*p != ':') {
			continue;
		}
		*dev = fio_devs[i].dev + (atoi(path + strlen(fio_devs[i].name)) << fio_devs[i].shift);
		if (rest != NULL) {
			*rest = p + 1;
		}
		return 1;
	}
	if (rest != NULL) {
		*rest = path;
	}
	*dev = def;
	return 0;
}

/* Returns 1 for a known device even if "dev<n>:path" does not fit. */
int fio_makepath(char *buf, int size, const char *path, int dev)
{
	char prefix[16];
	char *s;
	int i;

	for (i = 0; i < ARRAY_COUNT(fio_devs); i++) {
		if (fio_devs[i].dev != (dev & fio_devs[i].mask)) {
			continue;
		}
		if (size <= 0) {
			return 1;
		}
		sprintf(prefix, "%s%d:", fio_devs[i].name, (dev & ~fio_devs[i].mask) >> fio_devs[i].shift);
		for (s = prefix; *s != '\0' && size-- > 1;) {
			*buf++ = *s++;
		}
		while (*path != '\0' && size-- > 1) {
			*buf++ = *path++;
		}
		*buf = '\0';
		return 1;
	}
	return 0;
}

FIO *fio_fopen(const char *path, const char *mode)
{
	const char *name;
	int dev;
	int flags;

	if (strcmp(mode, "rw") == 0) {
		flags = SCE_RDWR | SCE_CREAT;
	} else if (strcmp(mode, "r") == 0) {
		flags = SCE_RDONLY;
	} else if (strcmp(mode, "w") == 0) {
		flags = SCE_WRONLY | SCE_CREAT | SCE_TRUNC;
	} else {
		return NULL;
	}
	fio_parsedev(path, &name, &dev, 0);
	if (dev == 0) {
		return NULL;
	}
	return fio_open(name, dev, flags);
}

/* Takes a path without its device prefix. Only mem, pfs and HDD use the unit. */
FIO *fio_open(const char *path, int dev, int flags)
{
	char name[FIO_PATH_SIZE];
	FIO *fp;
	int type;
	int i;
	int ret;
	const char *s;
	char *d;

	fio_init();
	type = dev & FIO_DEVMASK;
	if (dev == 0) {
		return NULL;
	}
	WaitSema(fio_sema);
	for (i = 0; i < FIO_MAXFILES; i++) {
		if (fio_files[i].dev == 0) {
			break;
		}
	}
	if (i >= FIO_MAXFILES) {
		SignalSema(fio_sema);
		return NULL;
	}
	fp = &fio_files[i];
	fp->fd = -1;
	fp->slot = 0;
	fp->port = 0;
	fp->size = 0;
	fp->pos = 0;
	fp->blkmask = 0;
	fp->fs = NULL;
	fp->ino = 0;

	switch (type) {
	case FIO_CDROM:
		strcpy(name, "cdrom0:\\");
		strcat(name, ""); /* redundant as written */
		d = name + strlen(name);
		for (s = path; *s != '\0'; s++, d++) {
			if (*s == '/') {
				*d = '\\';
			} else {
				*d = islower(*s) ? toupper(*s) : *s;
			}
		}
		*d = '\0';
		strcat(name, ";1");
		sceCdDiskReady(0);
		break;
	case FIO_MC:
	case FIO_MEM:
		sprintf(name, "%s", path);
		break;
	case FIO_HOST:
		sprintf(name, "host:%s", path);
		break;
	case FIO_HDD:
		sprintf(name, "hdd%d:__linux.%d", FIO_UNIT(dev), FIO_PART(dev));
		break;
	case FIO_PFS:
		sprintf(name, "pfs%d:%s", FIO_UNIT(dev), path);
		break;
	default:
		SignalSema(fio_sema);
		return NULL;
	}

	switch (type) {
	case FIO_MC:
		fp->fd = mc_open(fp->port, fp->slot, name, flags);
		break;
	case FIO_CDROM:
	case FIO_HOST:
	case FIO_PFS:
		fp->fd = sceOpen(name, flags);
		break;
	case FIO_HDD:
		if ((ret = hdd_findpart(dev)) == -1) {
			fp->fd = ret;
			break;
		}
		fp->fd = sceOpen(name, SCE_RDONLY);
		fp->fs = ext2_mount(fp->fd);
		if (fp->fs != NULL) {
			fp->ino = ext2_namei(fp->fs, path);
			DPRINTF(("fio_open: %s is inode %d\n", path, fp->ino));
		}
		if (fp->fs == NULL || fp->ino == 0) { /* NOTE: bug: a failed lookup leaks the mount */
			sceClose(fp->fd);
			fp->fd = -1;
			break;
		}
		ext2_iget(fp->fs, fp->ino);
		fp->size = fp->fs->inode.i_size;
		fp->blkmask = fp->fs->blksize - 1;
		break;
	case FIO_MEM:
		fp->fd = mem_open(name, dev, flags);
		break;
	default: /* redundant as written */
		fp->fd = -1;
		break;
	}
	if (fp->fd >= 0) {
		fp->dev = type;
	} else {
		fp = NULL;
	}
	SignalSema(fio_sema);
	return fp;
}

int fio_lseek(FIO *fp, int offset, int whence)
{
	int ret;

	WaitSema(fio_sema);
	ret = fio_lseek_unlocked(fp, offset, whence);
	SignalSema(fio_sema);
	return ret;
}

static int fio_lseek_unlocked(FIO *fp, int offset, int whence)
{
	int ret;

	switch (fp->dev) {
	case FIO_MC:
		ret = mc_lseek(fp->fd, offset, whence);
		break;
	case FIO_CDROM:
	case FIO_HOST:
	case FIO_PFS:
		ret = sceLseek(fp->fd, offset, whence);
		break;
	case FIO_HDD:
		switch (whence) {
		case SCE_SEEK_SET:
			ret = fp->pos = offset;
			break;
		case SCE_SEEK_CUR:
			ret = fp->pos += offset;
			break;
		case SCE_SEEK_END:
			ret = fp->pos = fp->size + offset;
			break;
		default:
			ret = -1;
			break;
		}
		if (fp->pos < 0 || fp->size < fp->pos) {
			fp->pos = 0;
			ret = -1;
		}
		break;
	case FIO_MEM:
		ret = mem_lseek(fp->fd, offset, whence);
		break;
	default:
		ret = -1;
		break;
	}
	return ret;
}

int fio_write(FIO *fp, const void *buf, int len)
{
	int ret;

	WaitSema(fio_sema);
	switch (fp->dev) {
	case FIO_MC:
		ret = mc_write(fp->fd, buf, len);
		break;
	case FIO_CDROM:
	case FIO_HOST:
	case FIO_PFS:
		ret = sceWrite(fp->fd, buf, len);
		break;
	case FIO_MEM:
		ret = mem_write(fp->fd, buf, len);
		break;
	default:
		ret = -1;
		break;
	}
	SignalSema(fio_sema);
	return ret;
}

/* Returns the partial byte count if a later write fails. */
int fio_writeall(FIO *fp, const void *buf, int len)
{
	int done;
	int n;

	for (done = 0; len > 0; done += n) {
		n = fio_write(fp, (const char *)buf + done, len);
		len -= n;
		if (n == 0) {
			return done;
		}
		if (n < 0) {
			return done ? done : n;
		}
	}
	return done;
}

int fio_read(FIO *fp, void *buf, int len)
{
	int ret;

	WaitSema(fio_sema);
	switch (fp->dev) {
	case FIO_MC:
		ret = mc_read(fp->fd, buf, len);
		break;
	case FIO_CDROM:
	case FIO_HOST:
	case FIO_PFS:
		ret = sceRead(fp->fd, buf, len);
		break;
	case FIO_HDD:
		ret = fio_hdd_read(fp, buf, len);
		break;
	case FIO_MEM:
		ret = mem_read(fp->fd, buf, len);
		break;
	default:
		ret = -1;
		break;
	}
	SignalSema(fio_sema);
	return ret;
}

/* Returns the partial byte count on EOF or a later read error. */
int fio_readall(FIO *fp, void *buf, int len)
{
	int done;
	int n;

	for (done = 0; len > 0; done += n) {
		n = fio_read(fp, (char *)buf + done, len);
		len -= n;
		if (n == 0) {
			return done;
		}
		if (n < 0) {
			return done ? done : n;
		}
	}
	return done;
}

int fio_size(FIO *fp)
{
	int pos;
	int size;

	if (fp->dev == FIO_HDD) {
		return fp->size;
	}
	WaitSema(fio_sema);
	pos = fio_lseek_unlocked(fp, 0, SCE_SEEK_CUR);
	if (pos < 0) {
		SignalSema(fio_sema);
		return pos;
	}
	size = fio_lseek_unlocked(fp, 0, SCE_SEEK_END);
	fio_lseek_unlocked(fp, pos, SCE_SEEK_SET);
	SignalSema(fio_sema);
	return size;
}

void fio_close(FIO *fp)
{
	if (fp->dev == 0 || fp->fd < 0) {
		return;
	}
	WaitSema(fio_sema);
	switch (fp->dev) {
	case FIO_MC:
		mc_close(fp->fd);
		break;
	case FIO_CDROM:
	case FIO_HOST:
	case FIO_PFS:
		sceClose(fp->fd);
		break;
	case FIO_HDD:
		sceClose(fp->fd);
		ext2_umount(fp->fs);
		fp->pos = fp->size = -1;
		fp->fs = NULL;
		break;
	case FIO_MEM:
		mem_close(fp->fd);
		break;
	}
	fp->dev = 0;
	SignalSema(fio_sema);
	fp->fd = -1;
}

/* Returns each data block to the front of the cache for immediate reuse. */
static int fio_hdd_read(FIO *fp, void *buf, int len)
{
	struct bcache *cb;
	int done;
	int off;
	int n;
	int blk;

	done = 0;
	do {
		off = fp->pos & fp->blkmask;
		n = MIN(off + len, fp->fs->blksize) - off;
		n = MIN(n, fp->size - fp->pos);
		if (n == 0) {
			return done;
		}
		len -= n;
		ext2_bmap(fp->fs, fp->pos, &blk);
		done += n;
		cb = bcache_get(blk);
		memcpy(buf, cb->data + off, n);
		buf = (char *)buf + n;
		bcache_put(cb, BCACHE_DROP);
		fp->pos += n;
	} while (len > 0);
	return done;
}
