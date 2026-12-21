/*
 * MCMAN: the memory cards in the slots of the two controller ports, PS2 and
 * PS1 cards alike. The calls of the library check the card first, then go to
 * the file system of its type; a card that stops answering loses its open
 * files and its cached clusters.
 */

#include <kernel.h>
#include <kerror.h>
#include <sysclib.h>
#include <cdvdman.h>
#include <bcd.h>
#include "mcman_internal.h"

static char __ps2_libinfo__[16] = "PsIImcman   2320";    /* unused, but part of the layout */

int PS1CardFlag = 0;

MC_FHANDLE mcman_fdtable[MCMAN_MAXFD];
MCDevInfo mcman_devinfos[MCMAN_MAXPORT][MCMAN_MAXSLOT];

ModuleInfo Module = { "mcman", 0x021a };

extern struct _iop_library _exp_mcman;

/* Errors that invalidate the open files and cached clusters of a card. */
#define MC_INVALIDATE(port, slot) { \
    mcman_invhandles((port), (slot)); \
    mcman_clearcache((port), (slot)); \
}

#define MC_FATAL_ERROR (-10)
#define MC_FAILED(r)   ((r) <= MC_FATAL_ERROR)

int mcman_chrpos(const u_char *str, int chr)
{
	const u_char *p;

	for (p = str; *p; p++) {
		if (*p == (chr & 0xff))
			break;
	}
	if (*p == (chr & 0xff))
		return p - str;
	return -1;
}

static int mcman_unload(int arg);

int start(int argc, char *argv[])
{
	if (argc < 0)
		return mcman_unload(-argc);

	if (RegisterLibraryEntries(&_exp_mcman) != 0)
		return NO_RESIDENT_END;

	CpuEnableIntr();
	mcman_initPS2com();
	mcman_initPS1PDAcom();
	mcman_initcache();
	mcman_initdev();

	return REMOVABLE_RESIDENT_END;
}

static int mcman_unload(int arg)
{
	int state;
	int ret;

	CpuSuspendIntr(&state);
	ret = ReleaseLibraryEntries(&_exp_mcman);
	CpuResumeIntr(state);

	if (ret == 0 || ret == KE_LIBRARY_NOTFOUND) {
		mcman_deinitdev();
		McCloseAll();
		mcman_deinitPS2com();
		mcman_deinitPS1PDAcom();
		return NO_RESIDENT_END;
	}
	return REMOVABLE_RESIDENT_END;
}

int McGetSlotMax(int port)
{
	return sio2_mtap_get_slot_max2(MC_SIO2_PORT(port));
}

int McGetFormat(int port, int slot)
{
	return mcman_devinfos[port][slot].cardform;
}

int McGetMcType(int port, int slot)
{
	return mcman_devinfos[port][slot].cardtype;
}

ModuleInfo *McGetModuleInfo(void)
{
	return &Module;
}

void McSetPS1CardFlag(int flag)
{
	/* PS1 cards stay disabled. */
}

int McGetFreeClusters(int port, int slot)
{
	int mcfree;

	if (mcman_devinfos[port][slot].cardform == MC_FORMAT_UNKNOWN)
		return 0;

	if (mcman_devinfos[port][slot].freeclusters >= 0)
		return mcman_devinfos[port][slot].freeclusters;

	switch (mcman_devinfos[port][slot].cardtype) {
	case sceMcTypePS1:
	case sceMcTypePDA:
		mcfree = mcman_findfree1(port, slot, 0);
		break;
	case sceMcTypePS2:
		mcfree = mcman_findfree2(port, slot, 0);
		break;
	default:
		mcfree = 0;
		break;
	}
	if (mcfree == sceMcResFullDevice)
		mcfree = 0;

	return mcfree;
}

void mcman_wmemset(void *buf, u_int size, int value)
{
	int *p = buf;

	size /= 4;
	while (size--)
		*p++ = value;
}

int mcman_calcEDC(void *buf, int size)
{
	u_char *p = buf;
	u_int checksum;

	checksum = 0;
	while (size-- != 0)
		checksum ^= *p++;

	return checksum & 0xff;    /* redundant as written */
}

/* a name may not hold wildcards or control characters */
int mcman_checkpath(const u_char *str)
{
	const u_char *p = str;

	while (*p) {
		if (*p == '?' || *p == '*' || *p < ' ')
			return 0;
		p++;
	}
	return 1;
}

/* whether the last element of the path is "." or ".." */
int mcman_isdotentry(const u_char *path)
{
	int pos, n;
	int ret;

	pos = -1;
	while ((n = mcman_chrpos(path + pos + 1, '/')) >= 0)
		pos += n + 1;
	path += pos + 1;

	ret = 0;
	if (strcmp(path, ".") == 0 || strcmp(path, "..") == 0)
		ret = 1;

	return ret;
}

/* whether name matches pattern, which may hold the wildcards ? and * */
int mcman_checkdirpath(const u_char *name, const u_char *pattern)
{
	int pos, pos1, pos2, r;

next:
	pos1 = mcman_chrpos(pattern, '?');
	pos2 = mcman_chrpos(pattern, '*');

	if (pos1 >= 0 || pos2 >= 0) {
		pos = pos2;
		if (pos1 >= 0) {
			pos = pos1;
			if (pos2 >= 0) {
				pos = pos2;
				if (pos1 < pos2)
					pos = pos1;
			}
		}
		if (strncmp(pattern, name, pos) != 0)
			return 0;

		pattern += pos;
		name += pos;

		while (*pattern == '?') {
			if (*name == 0)
				return 1;    /* NOTE: bug: ignores the rest of the pattern */
			pattern++;
			name++;
		}
		if (*pattern != '*')
			goto next;

		while (*pattern == '*' || *pattern == '?')
			pattern++;

		if (*pattern != 0) {
			do {
				pos = mcman_chrpos(name, *pattern);
				name += pos;
				if (pos < 0)
					return 0;
				r = mcman_checkdirpath(name, pattern);
				name++;
			} while (r == 0);
		}
		return 1;
	}
	return strcmp(pattern, name) == 0;
}

void mcman_invhandles(int port, int slot)
{
	int i;

	for (i = 0; i < MCMAN_MAXFD; i++) {
		if (mcman_fdtable[i].port == port && mcman_fdtable[i].slot == slot)
			mcman_fdtable[i].status = 0;
	}
}

int McCloseAll(void)
{
	int fd, rc, rv;

	rv = 0;
	for (fd = 0; fd < MCMAN_MAXFD; fd++) {
		if (mcman_fdtable[fd].status) {
			rc = McClose(fd);
			if (rc < rv)
				rv = rc;
		}
	}
	return rv;
}

#define MC_PS1_DISABLED (-19)

int McDetectCard(int port, int slot)
{
	int r;
	int cardtype = mcman_devinfos[port][slot].cardtype;

	if (cardtype == sceMcTypeNoCard || cardtype == sceMcTypePS2) {
		r = mcman_probePS2Card2(port, slot);
		if (!MC_FAILED(r)) {
			mcman_devinfos[port][slot].cardtype = sceMcTypePS2;
			return r;
		}
		r = mcman_probePS1Card2(port, slot);
		if (!MC_FAILED(r)) {
			if (!mcman_probePDACard(port, slot)) {
				mcman_devinfos[port][slot].cardtype = sceMcTypePDA;
			} else {
				mcman_devinfos[port][slot].cardtype = sceMcTypePS1;
				if (!PS1CardFlag)
					return MC_PS1_DISABLED;
			}
			return r;
		}
	} else {
		r = mcman_probePS1Card2(port, slot);
		if (r == sceMcResSucceed) {
			if (PS1CardFlag)
				return sceMcResSucceed;
			if (mcman_devinfos[port][slot].cardtype == sceMcTypePS1)
				return MC_PS1_DISABLED;
			return sceMcResSucceed;
		}
		if (r > MC_FATAL_ERROR && r < 0) {
			if (!mcman_probePDACard(port, slot)) {
				mcman_devinfos[port][slot].cardtype = sceMcTypePDA;
			} else {
				mcman_devinfos[port][slot].cardtype = sceMcTypePS1;
				if (!PS1CardFlag)
					return MC_PS1_DISABLED;
			}
			return r;
		}
		r = mcman_probePS2Card2(port, slot);
		if (!MC_FAILED(r)) {
			mcman_devinfos[port][slot].cardtype = sceMcTypePS2;
			return r;
		}
	}

	if (mcman_devinfos[port][slot].cardtype) {
		mcman_devinfos[port][slot].cardtype = sceMcTypeNoCard;
		mcman_devinfos[port][slot].cardform = MC_FORMAT_UNKNOWN;
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McDetectCard2(int port, int slot)
{
	int r;
	int cardtype = mcman_devinfos[port][slot].cardtype;

	if (cardtype == sceMcTypeNoCard || cardtype == sceMcTypePS2) {
		r = mcman_probePS2Card(port, slot);
		if (!MC_FAILED(r)) {
			mcman_devinfos[port][slot].cardtype = sceMcTypePS2;
			return r;
		}
		r = mcman_probePS1Card(port, slot);
		if (!MC_FAILED(r)) {
			if (!mcman_probePDACard(port, slot)) {
				mcman_devinfos[port][slot].cardtype = sceMcTypePDA;
			} else {
				mcman_devinfos[port][slot].cardtype = sceMcTypePS1;
				if (!PS1CardFlag)
					return MC_PS1_DISABLED;
			}
			return r;
		}
	} else {
		r = mcman_probePS1Card(port, slot);
		if (r == sceMcResSucceed) {
			if (PS1CardFlag)
				return sceMcResSucceed;
			if (mcman_devinfos[port][slot].cardtype == sceMcTypePS1)
				return MC_PS1_DISABLED;
			return sceMcResSucceed;
		}
		if (r > MC_FATAL_ERROR && r < 0) {
			if (!mcman_probePDACard(port, slot)) {
				mcman_devinfos[port][slot].cardtype = sceMcTypePDA;
			} else {
				mcman_devinfos[port][slot].cardtype = sceMcTypePS1;
				if (!PS1CardFlag)
					return MC_PS1_DISABLED;
			}
			return r;
		}
		r = mcman_probePS2Card(port, slot);
		if (!MC_FAILED(r)) {
			mcman_devinfos[port][slot].cardtype = sceMcTypePS2;
			return r;
		}
	}

	if (mcman_devinfos[port][slot].cardtype) {
		mcman_devinfos[port][slot].cardtype = sceMcTypeNoCard;
		mcman_devinfos[port][slot].cardform = MC_FORMAT_UNKNOWN;
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McOpen(int port, int slot, const u_char *filename, int flags)
{
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (filename == NULL || *filename == 0)
		return sceMcResNoEntry;

	if (!PS1CardFlag)
		flags &= ~sceMcFileAttrHidden;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_open1(port, slot, filename, flags);
	else
		r = mcman_open2(port, slot, filename, flags);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McClose(int fd)
{
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	int r;

	if ((u_int)fd >= MCMAN_MAXFD || !fh->status)
		return sceMcResDeniedPermit;

	fh->status = 0;
	r = McDetectCard(fh->port, fh->slot);
	if (r != sceMcResSucceed)
		return r;

	r = McFlushCache(fh->port, fh->slot);
	if (MC_FAILED(r)) {
		MC_INVALIDATE(fh->port, fh->slot);
	}
	if (r != sceMcResSucceed)
		return r;

	if (fh->entry_dirty) {
		fh->entry_dirty = 0;
		if (mcman_devinfos[fh->port][fh->slot].cardtype != sceMcTypePS2)
			r = mcman_close1(fd);
		else
			r = mcman_close2(fd);

		if (MC_FAILED(r)) {
			MC_INVALIDATE(fh->port, fh->slot);
		}
		if (r != sceMcResSucceed)
			return r;
	}

	r = McFlushCache(fh->port, fh->slot);
	if (MC_FAILED(r)) {
		MC_INVALIDATE(fh->port, fh->slot);
	}
	return r;
}

int McFlush(int fd)
{
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	int r;

	if ((u_int)fd >= MCMAN_MAXFD || !fh->status)
		return sceMcResDeniedPermit;

	r = McDetectCard(fh->port, fh->slot);
	if (r != sceMcResSucceed)
		return r;

	r = McFlushCache(fh->port, fh->slot);
	if (MC_FAILED(r)) {
		MC_INVALIDATE(fh->port, fh->slot);
	}
	if (r != sceMcResSucceed) {
		fh->status = 0;
		return r;
	}

	if (fh->entry_dirty) {
		fh->entry_dirty = 0;
		if (mcman_devinfos[fh->port][fh->slot].cardtype != sceMcTypePS2)
			r = mcman_close1(fd);
		else
			r = mcman_close2(fd);

		if (MC_FAILED(r)) {
			MC_INVALIDATE(fh->port, fh->slot);
		}
		if (r != sceMcResSucceed) {
			fh->status = 0;
			return r;
		}
	}

	r = McFlushCache(fh->port, fh->slot);
	if (r < 0)
		fh->status = 0;
	if (MC_FAILED(r)) {
		MC_INVALIDATE(fh->port, fh->slot);
	}
	return r;
}

int McSeek(int fd, int offset, u_int origin)
{
	MC_FHANDLE *fh;
	int r;

	if ((u_int)fd >= MCMAN_MAXFD)
		return sceMcResDeniedPermit;

	fh = &mcman_fdtable[fd];
	if (!fh->status)
		return sceMcResDeniedPermit;

	r = McDetectCard(fh->port, fh->slot);
	if (r != sceMcResSucceed)
		return r;

	switch (origin) {
	case SEEK_SET:
		r = offset;
		break;
	case SEEK_END:
		r = fh->filesize + offset;
		break;
	case SEEK_CUR:
	default:
		r = fh->position + offset;
		break;
	}
	if (r < 0)
		r = 0;

	return fh->position = r;
}

int McRead(int fd, void *buf, int length)
{
	int r;

	if ((u_int)fd >= MCMAN_MAXFD)
		return sceMcResDeniedPermit;
	if (!mcman_fdtable[fd].status)
		return sceMcResDeniedPermit;
	if (!mcman_fdtable[fd].rdflag)
		return sceMcResDeniedPermit;

	r = McDetectCard(mcman_fdtable[fd].port, mcman_fdtable[fd].slot);
	if (r != sceMcResSucceed)
		return r;

	if (mcman_devinfos[mcman_fdtable[fd].port][mcman_fdtable[fd].slot].cardtype != sceMcTypePS2)
		r = mcman_read1(fd, buf, length);
	else
		r = mcman_read2(fd, buf, length);

	if (r < 0)
		mcman_fdtable[fd].status = 0;

	if (MC_FAILED(r)) {
		MC_INVALIDATE(mcman_fdtable[fd].port, mcman_fdtable[fd].slot);
	}
	return r;
}

int McWrite(int fd, void *buf, int length)
{
	int r;

	if ((u_int)fd >= MCMAN_MAXFD || !mcman_fdtable[fd].status)
		return sceMcResDeniedPermit;

	if (!mcman_fdtable[fd].wrflag)
		return sceMcResDeniedPermit;

	r = McDetectCard(mcman_fdtable[fd].port, mcman_fdtable[fd].slot);
	if (r != sceMcResSucceed)
		return r;

	if (mcman_devinfos[mcman_fdtable[fd].port][mcman_fdtable[fd].slot].cardtype != sceMcTypePS2)
		r = mcman_write1(fd, buf, length);
	else
		r = mcman_write2(fd, buf, length);

	if (r < 0)
		mcman_fdtable[fd].status = 0;

	if (MC_FAILED(r)) {
		MC_INVALIDATE(mcman_fdtable[fd].port, mcman_fdtable[fd].slot);
	}
	return r;
}

int McGetDir(int port, int slot, const u_char *dirname, int flags, int maxent, sceMcTblGetDir *info)
{
	int r;
	u_short mode = flags;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (dirname == NULL || *dirname == 0)
		return sceMcResNoEntry;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_getdir1(port, slot, dirname, mode, maxent, info);
	else
		r = mcman_getdir2(port, slot, dirname, mode, maxent, info);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McGetEntSpace(int port, int slot, const u_char *dirname)
{
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (dirname == NULL || *dirname == 0)
		return sceMcResNoEntry;

	if (mcman_devinfos[port][slot].cardtype == sceMcTypePS2)
		r = mcman_getentspace(port, slot, dirname);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int mcman_dread(int fd, struct dirent *dirent)
{
	int r;

	if ((u_int)fd >= MCMAN_MAXFD || !mcman_fdtable[fd].status)
		return sceMcResDeniedPermit;

	if (!mcman_fdtable[fd].drdflag)
		return sceMcResDeniedPermit;

	r = McDetectCard(mcman_fdtable[fd].port, mcman_fdtable[fd].slot);
	if (r != sceMcResSucceed)
		return r;

	if (mcman_devinfos[mcman_fdtable[fd].port][mcman_fdtable[fd].slot].cardtype != sceMcTypePS2)
		r = mcman_dread1(fd, dirent);
	else
		r = mcman_dread2(fd, dirent);

	if (r < 0)
		mcman_fdtable[fd].status = 0;

	if (MC_FAILED(r)) {
		MC_INVALIDATE(mcman_fdtable[fd].port, mcman_fdtable[fd].slot);
	}
	return r;
}

int mcman_getstat(int port, int slot, const u_char *filename, struct stat *stat)
{
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (filename == NULL || *filename == 0)
		return sceMcResNoEntry;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_getstat1(port, slot, filename, stat);
	else
		r = mcman_getstat2(port, slot, filename, stat);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McSetFileInfo(int port, int slot, const u_char *filename, sceMcTblGetDir *info, int flags)
{
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (filename == NULL || *filename == 0)
		return sceMcResNoEntry;

	if (mcman_isdotentry(filename))
		return sceMcResDeniedPermit;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_setinfo1(port, slot, filename, info, flags);
	else
		r = mcman_setinfo2(port, slot, filename, info, flags);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}

	if (r == sceMcResSucceed) {
		r = McFlushCache(port, slot);
		if (MC_FAILED(r)) {
			MC_INVALIDATE(port, slot);
		}
	}
	return r;
}

int McChDir(int port, int slot, const u_char *newdir, u_char *currentdir)
{
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (newdir == NULL || *newdir == 0)
		return sceMcResNoEntry;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		currentdir[0] = 0;
	else
		r = mcman_chdir(port, slot, newdir, currentdir);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McDelete(int port, int slot, const u_char *filename, int flags)
{
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (filename == NULL || *filename == 0)
		return sceMcResNoEntry;

	if (mcman_isdotentry(filename))
		return sceMcResDeniedPermit;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_delete1(port, slot, filename, flags);
	else
		r = mcman_delete2(port, slot, filename, flags);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McFormat(int port, int slot)
{
	int r;

	mcman_invhandles(port, slot);

	r = McDetectCard(port, slot);
	if (r < sceMcResNoFormat)
		return r;

	mcman_clearcache(port, slot);

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_format1(port, slot);
	else
		r = mcman_format2(port, slot);

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McUnformat(int port, int slot)
{
	int r;

	mcman_invhandles(port, slot);

	r = McDetectCard(port, slot);
	if (r < sceMcResNoFormat)
		return r;

	mcman_clearcache(port, slot);

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2)
		r = mcman_unformat1(port, slot);
	else
		r = mcman_unformat2(port, slot);

	mcman_devinfos[port][slot].cardform = MC_FORMAT_UNKNOWN;

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

int McRename(int port, int slot, const u_char *oldname, const u_char *newname)
{
	sceMcTblGetDir info;
	int pos;
	int r;

	r = McDetectCard(port, slot);
	if (r != sceMcResSucceed)
		return r;

	if (oldname == NULL || *oldname == 0 || newname == NULL || *newname == 0)
		return sceMcResNoEntry;

	if (mcman_isdotentry(oldname))
		return sceMcResDeniedPermit;

	if (mcman_devinfos[port][slot].cardtype != sceMcTypePS2) {
		/* on a PS1 card the name is in the entry: only the last element of newname counts */
		pos = -1;
		while ((r = mcman_chrpos(newname + pos + 1, '/')) >= 0)
			pos += r + 1;
		strcpy(info.EntryName, newname + pos + 1); /* NOTE: bug: the last component can overflow EntryName. */
		r = mcman_setinfo1(port, slot, oldname, &info, MC_INFO_NAME);
	} else {
		r = mcman_rename2(port, slot, oldname, newname);
	}

	if (MC_FAILED(r)) {
		MC_INVALIDATE(port, slot);
	}
	return r;
}

#define MC_RTC_ERROR        0x80
#define MC_RTC_BASE_YEAR    2000
#define MC_RTC_TRIES        64

int mcman_getmcrtime(sceMcStDateTime *tm)
{
	sceCdCLOCK cdtime;
	int retries, month;

	retries = MC_RTC_TRIES;
	do {
		if (sceCdRC(&cdtime))
			break;
	} while (--retries);

	/* Use a fixed date when the clock reports an error. */
	if (cdtime.stat & MC_RTC_ERROR) {    /* NOTE: bug: stat can be unset after the last retry */
		tm->Year = MC_RTC_BASE_YEAR;
		tm->Month = 3;
		tm->Day = 4;
		tm->Hour = 0;
		tm->Min = 0;
		tm->Sec = 0;
		tm->Resv2 = 0;
		return 0;
	}

	tm->Resv2 = 0;
	tm->Sec = BCD2DEC(cdtime.second);
	tm->Min = BCD2DEC(cdtime.minute);
	tm->Hour = BCD2DEC(cdtime.hour);
	tm->Day = BCD2DEC(cdtime.day);
	month = cdtime.month & 0xf;
	if (cdtime.month & 0x10)
		month += 10;
	tm->Month = month;
	tm->Year = (cdtime.year >> 4) * 10 + ((cdtime.year & 0xf) | MC_RTC_BASE_YEAR);
	return 0;
}
