/*
 * The "mc0:" device: files on the memory card through libmc. Each request
 * is waited for; a request libmc refuses, or a reply to another request,
 * stops the program with a message.
 */

#include <stdio.h>
#include <string.h>
#include <sifdev.h>
#include <libmc.h>
#include "fio.h"
#include "boot/cpu.h"
#include "boot/dbg.h"
#include "boot/util.h"
#include "gfx/vbl.h"

/* The requests by sceMcSync number, for the messages. */
/* clang-format off */
static char *mc_funcname[] = {
	"ERR", "GetInfo", "Open", "Close", "Seek", "Read", "Write", "ERR",
	"ERR", "ERR", "Flush", "Mkdir", "ChDir", "GetDir", "SetFileInfo", "Delete",
	"Format", "Unformat",
};
/* clang-format on */

static int mc_needinit = 1;
static int mc_unused = 0;      /* unused, but part of the layout */
static volatile int mc_flag = 0; /* unused, but part of the layout */

static sceMcTblGetDir mc_dirent __attribute__((aligned(EE_CACHE_LINE_SIZE)));

/* Stops if libmc could not queue the request. */
#define MC_EXEC(no, ret) \
    if ((ret) > 0) { \
        dbg_printf("# MC: cannot exec %s : busy\n", mc_funcname[no]); \
        while (1) ; \
    } else if ((ret) < 0) { \
        dbg_printf("# MC: cannot exec %s : error\n", mc_funcname[no]); \
        while (1) ; \
    }

#define MC_SYNC_POLL    1

/* Waits for vertical blank between polls. */
#define MC_SYNC(no, result) { \
    int cmd; \
    while (sceMcSync(MC_SYNC_POLL, &cmd, &(result)) == sceMcExecRun) { \
        vbl_wait(); \
    } \
    if (cmd != (no)) { \
        dbg_printf("# MC: %s : unmuch command result(%s)\n", mc_funcname[no], mc_funcname[cmd]); \
        while (1) ; \
    } \
}

#define MC_INIT() \
    if (mc_needinit) { \
        sceMcInit(); \
        mc_needinit = 0; \
    }

void mc_set_flag(void)
{
	mc_flag = 1;
}

void mc_error(int no, int err)
{
	if (err >= 0) {
		return;
	}
	switch (err) {
	case sceMcResChangedCard:
		dbg_printf("# MC: %s: memorycard is changed\n", mc_funcname[no]);
		break;
	case sceMcResNoFormat:
		dbg_printf("# MC: %s memorycard is not formatted\n", mc_funcname[no]);
		break;
	case sceMcResFullDevice:
		dbg_printf("# MC: %s: memorycard full\n", mc_funcname[no]);
		break;
	case sceMcResNoEntry:
		if (no == sceMcFuncNoOpen) {
			dbg_printf("# MC: %s: invalid filename\n", mc_funcname[sceMcFuncNoOpen]);
		} else if (no == sceMcFuncNoMkdir) {
			dbg_printf("# MC: %s: dir already made\n", mc_funcname[sceMcFuncNoMkdir]);
		} else {
			dbg_printf("# MC: %s: not opened\n", mc_funcname[no]);
		}
		break;
	case sceMcResDeniedPermit:
		dbg_printf("# MC: %s: invalid openmode\n", mc_funcname[no]);
		break;
	case sceMcResUpLimitHandle:
		dbg_printf("# MC: %s: too many open files\n", mc_funcname[no]);
		break;
	default:
		dbg_printf("# MC: %s: no memorycard\n", mc_funcname[no]);
		break;
	}
	while (1)
		;
}

/* sceMcGetDir() modes */
#define MC_GETDIR_FIRST 0
#define MC_GETDIR_NEXT  1

#define MC_NOCARD_BELOW (-10)

/* Always checks slot zero. Both a card change and an unformatted PS2 card
   set *changed. Returns 0 or MC_ERR_*. */
int mc_check(int port, int slot, int *changed, int *nfree)
{
	int type, free, format;
	int ret, result;

	MC_INIT();
	ret = sceMcGetInfo(port, 0, &type, &free, &format);
	MC_EXEC(sceMcFuncNoCardInfo, ret);
	MC_SYNC(sceMcFuncNoCardInfo, result);
	if (result < sceMcResNoFormat) {
		if (result < MC_NOCARD_BELOW) {
			dbg_printf("# MC: not connect\n");
			return MC_ERR_NOCARD;
		}
		dbg_printf("# MC: GetInfo error\n");
		return MC_ERR_INFO;
	}
	if (type != sceMcTypePS2) {
		dbg_printf("# MC: not PS2 memcard(with MagicGate)\n");
		return MC_ERR_NOTPS2;
	}
	if (nfree != NULL) {
		*nfree = free;
	}
	if (changed != NULL) {
		*changed = result != sceMcResSucceed;
	}
	return 0;
}

int mc_open(int port, int slot, const char *name, int flags)
{
	int ret, result;

	MC_INIT();
	if (mc_check(port, slot, NULL, NULL) != 0) {
		return -1;
	}
	if (flags & (SCE_WRONLY | SCE_TRUNC)) {
		ret = sceMcDelete(port, slot, name);
		MC_EXEC(sceMcFuncNoDelete, ret);
		MC_SYNC(sceMcFuncNoDelete, result);
	}
	ret = sceMcOpen(port, slot, name, flags);
	MC_EXEC(sceMcFuncNoOpen, ret);
	MC_SYNC(sceMcFuncNoOpen, result);
	return result;
}

int mc_write(int fd, const void *buf, int len)
{
	int left;
	int ret, result;

	for (left = len; left > 0; left -= result) {
		ret = sceMcWrite(fd, buf, left);
		MC_EXEC(sceMcFuncNoWrite, ret);
		MC_SYNC(sceMcFuncNoWrite, result);
		if (result <= 0) {
			return left == len ? result : len - left;
		}
		buf = (const char *)buf + result;
	}
	return len;
}

int mc_read(int fd, void *buf, int len)
{
	int left;
	int ret, result;

	for (left = len; left > 0; left -= result) {
		ret = sceMcRead(fd, buf, left);
		MC_EXEC(sceMcFuncNoRead, ret);
		MC_SYNC(sceMcFuncNoRead, result);
		if (result <= 0) {
			return left == len ? result : len - left;
		}
		buf = (char *)buf + result;
	}
	return len;
}

void mc_close(int fd)
{
	int ret, result;

	ret = sceMcClose(fd);
	MC_EXEC(sceMcFuncNoClose, ret);
	MC_SYNC(sceMcFuncNoClose, result);
}

int mc_lseek(int fd, int offset, int whence)
{
	int ret, result;

	ret = sceMcSeek(fd, offset, whence);
	MC_EXEC(sceMcFuncNoSeek, ret);
	MC_SYNC(sceMcFuncNoSeek, result);
	return result;
}

int mc_chdir(int port, int slot, const char *path)
{
	int ret, result;

	ret = sceMcChdir(port, slot, path, NULL);
	MC_EXEC(sceMcFuncNoChDir, ret);
	MC_SYNC(sceMcFuncNoChDir, result);
	return result;
}

int mc_mkdir(int port, int slot, const char *path)
{
	int ret, result;

	ret = sceMcMkdir(port, slot, path);
	MC_EXEC(sceMcFuncNoMkdir, ret);
	MC_SYNC(sceMcFuncNoMkdir, result);
	return result;
}

int mc_setattr(int port, int slot, const char *name, int attr)
{
	int ret, result;

	mc_dirent.AttrFile = attr;
	ret = sceMcSetFileInfo(port, slot, name, &mc_dirent, sceMcFileInfoAttr);
	MC_EXEC(sceMcFuncNoFileInfo, ret);
	MC_SYNC(sceMcFuncNoFileInfo, result);
	return result;
}

int mc_getdir(int port, int slot, const char *name, int mode, int maxent, sceMcTblGetDir *table)
{
	int ret, result;

	MC_INIT();
	ret = sceMcGetDir(port, slot, name, mode, maxent, table);
	MC_EXEC(sceMcFuncNoGetDir, ret);
	MC_SYNC(sceMcFuncNoGetDir, result);
	return result;
}

int mc_delete(int port, int slot, const char *path)
{
	MC_INIT();
	return mc_deltree(port, slot, path, NULL);
}

/* Deletes one directory level. A non-NULL keep preserves path itself and
   the entry named by keep. */
int mc_deltree(int port, int slot, const char *path, const char *keep)
{
	char pattern[FIO_PATH_SIZE];
	char name[FIO_PATH_SIZE];
	int ret, result;
	int mode;

	MC_INIT();
	result = mc_getdir(port, slot, path, MC_GETDIR_FIRST, 1, &mc_dirent);
	if (result <= 0) {
		return (result == sceMcResNoEntry || result == 0) ? 0 : result;
	}
	if (mc_dirent.AttrFile & sceMcFileAttrSubdir) {
		sprintf(pattern, "%s/*", path);
		mode = MC_GETDIR_FIRST;
		while ((result = mc_getdir(port, slot, pattern, mode, 1, &mc_dirent)) > 0) {
			mode = MC_GETDIR_NEXT;
			if (strcmp(mc_dirent.EntryName, ".") == 0) {
				continue;
			}
			if (strcmp(mc_dirent.EntryName, "..") == 0) {
				continue;
			}
			if (keep != NULL && strcmp(mc_dirent.EntryName, keep) == 0) {
				continue;
			}
			sprintf(name, "%s/%s", path, mc_dirent.EntryName);
			dbg_printf("delete: %s\n", name);
			ret = sceMcDelete(port, slot, name);
			MC_EXEC(sceMcFuncNoDelete, ret);
			MC_SYNC(sceMcFuncNoDelete, result);
			if (result < 0 && result != sceMcResNoEntry) {
				return result;
			}
		}
	}
	if (keep != NULL) {
		return 0;
	}
	ret = sceMcDelete(port, slot, path);
	MC_EXEC(sceMcFuncNoDelete, ret);
	MC_SYNC(sceMcFuncNoDelete, result);
	if (result < 0) {
		dbg_printf("sceMcDelete(%s)=%d\n", path, result);
	}
	return result;
}

int mc_rename(int port, int slot, const char *from, const char *to)
{
	int ret, result;

	ret = sceMcRename(port, slot, from, to);
	MC_EXEC(sceMcFuncNoRename, ret);    /* NOTE: bug: mc_funcname ends before this request */
	MC_SYNC(sceMcFuncNoRename, result);
	return result;
}
