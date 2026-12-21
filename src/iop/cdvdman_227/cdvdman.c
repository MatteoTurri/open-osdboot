/*
 * CDVDMAN: the library of the CD/DVD drive. This file starts it and holds
 * the cdrom device of ioman, through which files of the disc are opened,
 * read and listed, and the drive is controlled with devctl().
 */

#include <kernel.h>
#include <thsemap.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <ioman.h>
#include <errno.h>
#include <dmacman.h>
#include "cdvdman.h"

extern cdvdman_internal cdvdman_istruct;

static char __ps2_libinfo__[16] = "PsIIcdvdman 2349"; /* unused, but part of the layout */

ModuleInfo Module = { "cdvd_driver", 0x021b };

#include <cdvdreg.h>

extern struct _iop_library _exp_cdvdman;

/* the operations of the cdrom device */
static int cdrom_init(), cdrom_deinit(), cdrom_open(), cdrom_close(), cdrom_read();
static int cdrom_lseek(), cdrom_ioctl(), cdrom_dopen(), cdrom_dread(), cdrom_getstat();
static int cdrom_devctl(), cdrom_ioctl2(), cdrom_nulldev();
static long long cdrom_nulldev64();

int cdvdman_srchspd = SCECdSpinStm;            /* the speed of the directory reads of the search */
int cdvdman_spinctl = -1;           /* the speed of the next read of a file, -1 for its own */
static int cdvdman_spinnom = -1;    /* the speed of all reads of files, -1 for that of the open */
static int cdvdman_trycnt = -1;     /* the retries of reads of files, -1 for the default */
int cdvdman_iocache = 0;            /* the sectors in the read buffer are valid */
static u_int cache_lsn = 0;          /* the first of them */
static u_int cached_sectors = 0;     /* how many there are */
static int cdvdman_strmerr = 0;     /* the error of the last stream read */

static iop_device_ops_t cdvdman_cddev_ops = {
	cdrom_init,
	cdrom_deinit,
	cdrom_nulldev,      /* format */
	cdrom_open,
	cdrom_close,
	cdrom_read,
	cdrom_nulldev,      /* write */
	cdrom_lseek,
	cdrom_ioctl,
	cdrom_nulldev,      /* remove */
	cdrom_nulldev,      /* mkdir */
	cdrom_nulldev,      /* rmdir */
	cdrom_dopen,
	cdrom_close,        /* dclose */
	cdrom_dread,
	cdrom_getstat,
	cdrom_nulldev,      /* chstat */
	cdrom_nulldev,      /* rename */
	cdrom_nulldev,      /* chdir */
	cdrom_nulldev,      /* sync */
	cdrom_nulldev,      /* mount */
	cdrom_nulldev,      /* umount */
	cdrom_nulldev64,    /* lseek64 */
	cdrom_devctl,
	cdrom_nulldev,      /* symlink */
	cdrom_nulldev,      /* readlink */
	cdrom_ioctl2,
};

static iop_device_t cdvdman_cddev = { "cdrom", IOP_DT_FS | IOP_DT_FSEXT, 1, "CD-ROM ", &cdvdman_cddev_ops };

static cdvdman_fhinfo cdvdman_fhinfo_tbl[CD_MAX_FILES];
u_char cdvdman_fsvrbuf[0x9b70];         /* the read buffer of cdvdfsv, the TOC buffer inside it */

int start(int argc, char *argv[])
{
	if (RegisterLibraryEntries(&_exp_cdvdman) != 0)
		return 1;
	DelDrv("cdrom");
	if (AddDrv(&cdvdman_cddev) != 0) {
		cdrom_deinit();
		return 1;
	}
	cdvdman_toc_ptr = cdvdman_fsvrbuf;
	cdvdman_init();
	SetRebootTimeLibraryHandlingMode(&_exp_cdvdman, 2);
	return 0;
}

/* the buffer cdvdfsv reads into */
void *sceGetFsvRbuf(void)
{
	return cdvdman_fsvrbuf;
}

static int cdrom_init(iop_device_t *dev)
{
	struct SemaParam sema;
	int i;
	struct EventFlagParam event;
	int param;

	printf("cdvdman Init\n");
	sema.attr = SA_THPRI;
	sema.initCount = 1;
	sema.maxCount = 1;
	sema.option = 0;
	cdvdman_istruct.checked_read = 0;
	cdvdman_istruct.wait_flag = 1;
	cdvdman_istruct.stream_flag = CD_STREAM_OFF;
	cdvdman_istruct.scmd_flag = 1;
	cdvdman_istruct.last_error = SCECdErNO;
	cdvdman_istruct.last_read_timeout = 0;
	cdvdman_istruct.power_flag = 0;
	cdvdman_ee_rpc_fno = 0;
	cdvdman_spinctl = -1;
	cdvdman_file_lock = CreateSema(&sema);
	event.attr = EA_MULTI;
	event.initPattern = 0;
	event.option = 0;
	cdvdman_interrupts_efid = CreateEventFlag(&event);
	cdvdman_scmd_event_id = CreateEventFlag(&event);
	cdvdman_ncmd_efid = CreateEventFlag(&event);
	cdvdman_sfile_event_id = CreateEventFlag(&event);
	ClearEventFlag(cdvdman_interrupts_efid, ~INTR_EF_FSV_POWEROFF);
	ClearEventFlag(cdvdman_interrupts_efid, ~INTR_EF_POWEROFF);
	SetEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE);
	SetEventFlag(cdvdman_ncmd_efid, 1);
	SetEventFlag(cdvdman_scmd_event_id, 1);
	SetEventFlag(cdvdman_sfile_event_id, 1);
	cdvdman_spinnom = -1;
	cdvdman_trycnt = -1;
	sceCdSC(CD_SC_BOOT_MODE, &param);
	for (i = 0; i < CD_MAX_FILES; i++)
		cdvdman_fhinfo_tbl[i].fd_flags = 0;
	return 0;
}

/* Called before a reboot of the IOP: stops the drive and its interrupts. */
void cdvdman_termcall(int with_stop)
{
	int i = 0;

	VERBOSE_KPRINTF(1, ("CDVD:library Terminate Call %d\n", with_stop));
	if (with_stop)
		return;
	for (; CDVDreg_SDATAIN & CDVD_SDATAIN_BUSY; i++) {
		if (i >= 50000)
			break;
		DelayThread(100);
	}
	sceCdBreak();
	sceCdSync(CD_SYNC_WAIT);
	if (dmac_ch_get_chcr(IOP_DMAC_CDVD) & DMAC_CHCR_TR)
		CDVDreg_ABORT = 1;
}

static int cdrom_deinit(iop_device_t *dev)
{
	int i;

	for (i = 0; i < CD_MAX_FILES; i++)
		cdvdman_fhinfo_tbl[i].fd_flags = 0;
	DeleteSema(cdvdman_file_lock);
	DeleteEventFlag(cdvdman_interrupts_efid);
	DeleteEventFlag(cdvdman_ncmd_efid);
	DeleteEventFlag(cdvdman_scmd_event_id);
	DeleteEventFlag(cdvdman_sfile_event_id);
	return 0;
}

/* 1 when the drive can take a read, an error if the tray is open or it stays busy */
static int cdvdman_devready(void)
{
	int i;

	i = 0;
	if (CDVDreg_STATUS & SCECdStatShellOpen)
		return -EIO;
	for (;; i++) {
		if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY
		    || cdvdman_istruct.checked_read) {
			if (i >= 100)
				return -EBUSY;
			DelayThread(10000);
		} else
			break;
	}
	return 1;
}

static int cdrom_dopen(iop_file_t *f, const char *dirname)
{
	int i;
	int ret;
	int len;
	int lsn;
	cdvdman_fhinfo *fh;
	char path[CD_PATH_BYTES];

	VERBOSE_PRINTF(1, ("fileIO DOPEN name= %s\n", dirname));
	WaitSema(cdvdman_file_lock);
	for (i = 0; i < CD_MAX_FILES; i++) {
		if (cdvdman_fhinfo_tbl[i].fd_flags == 0)
			break;
	}
	if (i == CD_MAX_FILES) {
		SignalSema(cdvdman_file_lock);
		return -ENFILE;
	}
	f->privdata = (void *)i;
	fh = &cdvdman_fhinfo_tbl[i];
	ret = cdvdman_devready();
	if (ret < 0) {
		SignalSema(cdvdman_file_lock);
		return ret;
	}
	strncpy(path, dirname, sizeof(path)); /* NOTE: bug: a full copy lacks a terminator. */
	if (strcmp(path, ".") == 0)
		strcpy(path, "\\.");
	len = strlen(path);
	len = (len >= 2) ? len - 2 : 0;
	if (strcmp(&path[len], "\\.") != 0)
		strcat(path, "\\."); /* NOTE: bug: no room check for the suffix. */
	cdvdman_srchspd = SCECdSpinStm;
	fh->file_lsn = 0;
	lsn = sceCdSearchDir(path);
	if (lsn < 0) {
		printf("open fail directory %s\n", path);
		SignalSema(cdvdman_file_lock);
		return -ENOENT;
	}
	fh->file_lsn = lsn;
	fh->read_pos = 0;
	fh->filemode = 0;
	fh->fd_flags = FD_OPEN;
	SignalSema(cdvdman_file_lock);
	return 0;
}

static void cdvdman_fillstat(const char *name, struct stat *buf, sceCdlFILE *fp)
{
	int i;
	u_int mode;

	buf->st_attr = 0;
	buf->st_private[5] = 0;
	buf->st_private[4] = 0;
	buf->st_private[3] = 0;
	buf->st_private[2] = 0;
	buf->st_private[1] = 0;
	buf->st_private[0] = 0;
	buf->st_hisize = 0;
	for (i = 0; i < 8; i++) {
		buf->st_ctime[i] = buf->st_atime[i] = buf->st_mtime[i] = fp->date[i];
	}
	buf->st_size = fp->size;
	if (fp->flag & ISO_DIRECTORY)
		mode = FIO_S_IFDIR | FIO_S_IXUSR | FIO_S_IXGRP | FIO_S_IXOTH;
	else
		mode = FIO_S_IFREG;
	buf->st_mode = mode | FIO_S_IRUSR | FIO_S_IRGRP | FIO_S_IROTH;
}

/* Adds the version ";1" to a file name that has none; 1 if it did. */
static int cdvdman_cdfname(char *filename)
{
	int len;

	len = strlen(filename);
	if (len < 3
	    || (filename[len - 2] != ';'
	        && filename[len - 1] != '1')) { /* NOTE: bug: tests ';' and '1' independently. */
		strcat(filename, ";1"); /* NOTE: bug: no room check for the suffix. */
		return 1;
	}
	return 0;
}

static int cdrom_getstat(iop_file_t *f, const char *name, struct stat *buf)
{
	int ret;
	sceCdlFILE fp;
	char filename[CD_PATH_BYTES];

	VERBOSE_PRINTF(1, ("fileIO GETSTAT name= %s\n", name));
	WaitSema(cdvdman_file_lock);
	ret = cdvdman_devready();
	if (ret < 0) {
		SignalSema(cdvdman_file_lock);
		return ret;
	}
	strncpy(filename, name, sizeof(filename)); /* NOTE: bug: a full copy lacks a terminator. */
	if (strcmp(filename, ".") == 0)
		strcpy(filename, "\\.");
	if (strcmp(filename, "\\") == 0)
		strcpy(filename, "\\.");
	if (strlen(filename) == 0)
		strcpy(filename, "\\.");
	cdvdman_srchspd = SCECdSpinStm;
	if (sceCdSearchFile(&fp, filename) == 0
	    && (cdvdman_cdfname(filename) == 0 || sceCdSearchFile(&fp, filename) == 0)) {
		printf("open fail name %s\n", name);
		SignalSema(cdvdman_file_lock);
		return -ENOENT;
	}
	cdvdman_fillstat(filename, buf, &fp);
	SignalSema(cdvdman_file_lock);
	return 1;
}

static int cdrom_dread(iop_file_t *f, struct dirent *buf)
{
	int ret;
	cdvdman_fhinfo *fh;
	sceCdlFILE fp;

	VERBOSE_PRINTF(1, ("fileIO DREAD\n"));
	WaitSema(cdvdman_file_lock);
	ret = cdvdman_devready();
	if (ret >= 0) {
		fh = &cdvdman_fhinfo_tbl[(int)f->privdata];
		cdvdman_srchspd = SCECdSpinStm;
		ret = sceCdReadDir(&fp, fh->file_lsn, fh->read_pos);
		if (ret < 0) {
			SignalSema(cdvdman_file_lock);
			return -ENOENT;
		}
		if (ret != 0) {
			ret = 1;
			fh->read_pos++;
		}
		strcpy(buf->d_name, fp.name); /* NOTE: bug: fp is unset at end of directory. */
		cdvdman_fillstat(fp.name, &buf->d_stat, &fp);
	}
	SignalSema(cdvdman_file_lock);
	return ret;
}

static int cdrom_open(iop_file_t *f, const char *name, int mode)
{
	int fds1;
	int i;
	int emptyfdfound;
	int streamfdfound;
	int ret;
	cdvdman_fhinfo *fh;
	char filename[CD_PATH_BYTES];
	sceCdlFILE fp;
	sceCdRMode rmode;

	fds1 = 0;
	VERBOSE_PRINTF(1, ("fileIO OPEN name= %s mode= 0x%08x\n", name, mode));
	WaitSema(cdvdman_file_lock);
	for (i = 0, emptyfdfound = 0, streamfdfound = 0; i < CD_MAX_FILES; i++) {
		if (cdvdman_fhinfo_tbl[i].fd_flags == 0 && !emptyfdfound) {
			fds1 = i;
			emptyfdfound = 1;
		}
		if (cdvdman_fhinfo_tbl[i].fd_flags & FD_STREAM)
			streamfdfound = 1;
	}
	if (!emptyfdfound || streamfdfound) {
		printf("open fail name %s\n", name);
		SignalSema(cdvdman_file_lock);
		return -ENFILE;
	}
	f->privdata = (void *)fds1;
	fh = &cdvdman_fhinfo_tbl[fds1];
	strncpy(filename, name, sizeof(filename)); /* NOTE: bug: a full copy lacks a terminator. */
	cdvdman_cdfname(filename);
	if (mode & SCE_CdSTREAM)
		cdvdman_srchspd = SCECdSpinStm;
	else if (cdvdman_spinnom == -1)
		cdvdman_srchspd = mode;
	else
		cdvdman_srchspd = cdvdman_spinnom != SCECdSpinStm;
	ret = cdvdman_devready();
	if (ret < 0) {
		SignalSema(cdvdman_file_lock);
		return ret;
	}
	if (sceCdSearchFile(&fp, filename) == 0) {
		printf("open fail name %s\n", filename);
		SignalSema(cdvdman_file_lock);
		return -ENOENT;
	}
	fh->fd_flags = FD_OPEN;
	cdvdman_srchspd = SCECdSpinStm;
	if (mode & SCE_CdSTREAM) {
		rmode.datapattern = SCECdSecS2048;
		rmode.spindlctrl = SCECdSpinStm;
		rmode.trycount = (cdvdman_trycnt != -1) ? cdvdman_trycnt : 0;
		if (!sceCdStStart(fp.lsn, &rmode)) {
			printf("stream open fail name %s\n", filename);
			fh->fd_flags = 0;
			SignalSema(cdvdman_file_lock);
			return -ENOENT;
		}
		cdvdman_strmerr = 0;
		fh->fd_flags |= FD_STREAM;
	}
	fh->file_lsn = fp.lsn;
	fh->file_size = fp.size;
	fh->read_pos = 0;
	fh->filemode = mode & ~SCE_CdSTREAM;
	f->mode = O_RDONLY;
	SignalSema(cdvdman_file_lock);
	return 0;
}

static int cdrom_close(iop_file_t *f)
{
	cdvdman_fhinfo *fh;

	VERBOSE_PRINTF(1, ("fileIO CLOSE\n"));
	WaitSema(cdvdman_file_lock);
	fh = &cdvdman_fhinfo_tbl[(int)f->privdata];
	if (fh->fd_flags & FD_STREAM) {
		cdvdman_strmerr = 0;
		if (!sceCdStStop()) {
			SignalSema(cdvdman_file_lock);
			return -EIO;
		}
	}
	fh->file_lsn = 0;
	fh->file_size = 0;
	fh->read_pos = 0;
	fh->fd_flags = 0;
	fh->filemode = SCECdSpinNom;
	f->mode = 0;
	SignalSema(cdvdman_file_lock);
	return 0;
}

/* the mode of the reads of a file opened with speed fmode */
static void cdvdman_iormode(sceCdRMode *rmode, int fmode)
{
	rmode->datapattern = SCECdSecS2048;
	rmode->trycount = (cdvdman_trycnt != -1) ? cdvdman_trycnt : CD_READ_TRIES;
	if (cdvdman_spinnom == -1) {
		switch (fmode) {
		case SCECdSpinStm:
			rmode->spindlctrl = SCECdSpinStm;
			break;
		case SCECdSpinNom:
			rmode->spindlctrl = SCECdSpinNom;
			break;
		case SCECdSpinX1:
			rmode->spindlctrl = SCECdSpinX1;
			break;
		case SCECdSpinX2:
			rmode->spindlctrl = SCECdSpinX2;
			break;
		case SCECdSpinX4:
			rmode->spindlctrl = SCECdSpinX4;
			break;
		case SCECdSpinX12:
			rmode->spindlctrl = SCECdSpinX12;
			break;
		case SCECdSpinMx:
			rmode->spindlctrl = SCECdSpinMx;
			break;
		default:
			rmode->spindlctrl = SCECdSpinNom;
			break;
		}
	} else {
		rmode->spindlctrl = cdvdman_spinnom;
	}
}

#define CACHE_SECTORS   8
#define CACHE_BYTES     (CACHE_SECTORS * CD_SECTOR_BYTES)

/* A full eight-sector chunk can go straight to a word-aligned destination.
   Partial reads use the shared buffer and keep the last sectors for the next call. */
static int cdrom_internal_read(iop_file_t *f, char *addr, int nbytes)
{
	int i;
	u_int first_lbn;
	u_int lsn;
	u_int pos;
	u_int end_lsn;
	int cached_tail;
	u_char *buf;
	u_int sectors;
	u_int nsec;
	int requested_sectors;
	int ret;
	int seg;
	int fds;
	u_int lbn;
	int sector_offset;
	cdvdman_fhinfo *fh;
	sceCdRMode rmode;

	sectors = 1;
	VERBOSE_PRINTF(1, ("cdvd fileIO read start\n"));
	ret = cdvdman_devready();
	if (ret < 0) {
		cdvdman_iocache = 0;
		return ret;
	}
	if (cdvdman_mediactl(MEDIA_FILE))
		cdvdman_iocache = 0;
	fds = (int)f->privdata;
	fh = &cdvdman_fhinfo_tbl[fds];
	cdvdman_iormode(&rmode, fh->filemode);
	if (nbytes < 0)
		return -EINVAL;
	i = 0;
	pos = fh->read_pos;
	lsn = fh->file_lsn;
	if (fh->file_size < pos + nbytes)
		nbytes = fh->file_size - pos;
	end_lsn = fh->file_size / CD_SECTOR_BYTES;
	if (fh->file_size & (CD_SECTOR_BYTES - 1))
		end_lsn++;
	end_lsn += lsn;
	VERBOSE_PRINTF(1, ("fds= %d read file_lbn= %d offset= %d\n", fds, lsn, pos));
	buf = NULL;
	while (nbytes != 0) {
		if (cdvdman_spinctl != -1) {
			rmode.spindlctrl = cdvdman_spinctl;
			switch (cdvdman_spinctl) {
			case SCECdSpinStm:
				fh->filemode = SCECdSpinStm;
				break;
			case SCECdSpinNom:
				fh->filemode = SCECdSpinNom;
				break;
			case SCECdSpinX1:
				fh->filemode = SCECdSpinX1;
				break;
			case SCECdSpinX2:
				fh->filemode = SCECdSpinX2;
				break;
			case SCECdSpinX4:
				fh->filemode = SCECdSpinX4;
				break;
			case SCECdSpinX12:
				fh->filemode = SCECdSpinX12;
				break;
			default:
				fh->filemode = SCECdSpinNom;
				break;
			}
		}
		seg = nbytes;
		cached_tail = 0;
		first_lbn = lbn = lsn + (pos / CD_SECTOR_BYTES);
		sector_offset = pos & (CD_SECTOR_BYTES - 1);
		if (nbytes > CACHE_BYTES) {
			seg = CACHE_BYTES;
			if (buf != NULL && sector_offset != 0 && cdvdman_iocache) {
				/* the rest of the last sector read is still in the buffer */
				cached_tail = CD_SECTOR_BYTES - sector_offset;
				optimized_memcpy(addr,
				    &cdvdman_toc_ptr[CD_SECTOR_BYTES * (sectors - 1) + sector_offset],
				    CD_SECTOR_BYTES - sector_offset);
				sectors = CACHE_SECTORS;
				lbn++;
				cdvdman_iocache = 0;
			} else if (sector_offset != 0) {
				sectors = CACHE_SECTORS + 1;
			} else {
				sectors = CACHE_SECTORS;
			}
		} else {
			requested_sectors = nbytes / CD_SECTOR_BYTES;
			if (nbytes & (CD_SECTOR_BYTES - 1))
				requested_sectors++;
			sectors = requested_sectors + (sector_offset != 0);
		}
		buf = cdvdman_toc_ptr;
		if (end_lsn < lbn + sectors)
			sectors = end_lsn - lbn;
		VERBOSE_PRINTF(1, ("sce_Read LBN= %d sectors= %d\n", lbn, sectors));
		if (cdvdman_iocache && lbn >= cache_lsn && cache_lsn + cached_sectors >= lbn + sectors) {
			optimized_memcpy(addr, &buf[CD_SECTOR_BYTES * (lbn - cache_lsn) + sector_offset], seg);
		} else if (!((u_int)addr & 3) && sector_offset == 0 && seg == CACHE_BYTES) {
			while (!sceCdRead(lbn, sectors, addr, &rmode)) {
				VERBOSE_PRINTF(1, ("sce_Read ON Delay\n"));
				DelayThread(10000);
			}
			sceCdSync(CD_SYNC_WAIT);
			ret = sceCdGetError();
			cdvdman_iocache = 0;
			if (ret != SCECdErNO) {
				printf("Read Error= 0x%02x\n", ret);
				break;
			}
		} else {
			nsec = (sectors < CACHE_SECTORS) ? CACHE_SECTORS : sectors;
			if (end_lsn < lbn + nsec)
				nsec = end_lsn - lbn;
			while (!sceCdRead(lbn, nsec, buf, &rmode)) {
				VERBOSE_PRINTF(1, ("sce_Read ON Delay\n"));
				DelayThread(10000);
			}
			sceCdSync(CD_SYNC_WAIT);
			ret = sceCdGetError();
			if (ret != SCECdErNO) {
				printf("Read Error= 0x%02x\n", ret);
				cdvdman_iocache = 0;
				break;
			}
			cache_lsn = first_lbn;
			cached_sectors = nsec;
			cdvdman_iocache = 1;
			if (cached_tail != 0)
				optimized_memcpy(addr + cached_tail, cdvdman_toc_ptr, seg - cached_tail);
			else
				optimized_memcpy(addr, &cdvdman_toc_ptr[sector_offset], seg);
		}
		if (seg <= 0) {
			cdvdman_spinctl = -1;
			return seg;
		}
		addr += seg;
		nbytes -= seg;
		pos += seg;
		i += seg;
	}
	fh->read_pos = pos;
	VERBOSE_PRINTF(1, ("fileIO read ended\n"));
	cdvdman_spinctl = -1;
	return i;
}

/* Reads a file opened as a stream, through the stream reader. */
static int cdrom_stream_read(iop_file_t *f, char *bbuf, int nbytes)
{
	cdvdman_fhinfo *fh;
	sceCdRMode rmode;
	u_int error;
	int buf;
	int sectors;

	fh = &cdvdman_fhinfo_tbl[(int)f->privdata];
	cdvdman_strmerr = 0;
	cdvdman_iormode(&rmode, fh->filemode);
	rmode.spindlctrl = SCECdSpinStm;
	rmode.trycount = 0;
	sectors = nbytes >> CD_SECTOR_SHIFT;
	buf = sceCdStRead(sectors, (u_int *)bbuf, STMBLK, &error);
	cdvdman_strmerr = error;
	fh->read_pos += buf << CD_SECTOR_SHIFT;
	return buf << CD_SECTOR_SHIFT;
}

static int cdrom_read(iop_file_t *f, void *buf, int nbytes)
{
	int ret;

	WaitSema(cdvdman_file_lock);
	if (cdvdman_fhinfo_tbl[(int)f->privdata].fd_flags & FD_STREAM)
		ret = cdrom_stream_read(f, buf, nbytes);
	else
		ret = cdrom_internal_read(f, buf, nbytes);
	SignalSema(cdvdman_file_lock);
	return ret;
}

static int cdrom_ioctl(iop_file_t *f, int cmd, void *param)
{
	int ret;

	ret = 0;
	switch (cmd) {
	case CDIOC_SPINCTRL:
		cdvdman_spinnom = -1;
		sceCdSpinCtrlIOP((u_int)param);
		break;
	default:
		printf("Un-support\n");
		ret = -EIO;
		break;
	}
	return ret;
}

static int cdrom_ioctl2(iop_file_t *f, int cmd, void *arg, u_int arglen, void *bufp, u_int buflen)
{
	cdvdman_fhinfo *fh;
	int ret;

	WaitSema(cdvdman_file_lock);
	fh = &cdvdman_fhinfo_tbl[(int)f->privdata];
	ret = 0;
	switch (cmd) {
	case CIOCSTREAMPAUSE:
		if (!(fh->fd_flags & FD_STREAM)) {
			ret = -EIO;
			break;
		}
		if (!sceCdStPause())
			ret = -EIO;
		break;
	case CIOCSTREAMRESUME:
		if (!(fh->fd_flags & FD_STREAM)) {
			ret = -EIO;
			break;
		}
		if (!sceCdStResume())
			ret = -EIO;
		break;
	case CIOCSTREAMSTAT:
		if (!(fh->fd_flags & FD_STREAM)) {
			ret = -EIO;
			break;
		}
		ret = sceCdStStat();
		break;
	default:
		printf("Un-support\n");
		ret = -EIO;
		break;
	}
	SignalSema(cdvdman_file_lock);
	return ret;
}

static int cdrom_devctl(iop_file_t *f, const char *name, int cmd, void *argp, u_int arglen, void *bufp, u_int buflen)
{
	int ret;
	int param;
	int disktype;

	if (cmd == CDIOC_BREAK) {
		ret = sceCdBreak() ? 0 : -EIO;
		sceCdSync(CD_SYNC_TIMEOUT_LONG);
		return ret;
	}
	WaitSema(cdvdman_file_lock);
	ret = 0;
	switch (cmd) {
	case CDIOC_SPINNOM:
		cdvdman_spinnom = SCECdSpinNom;
		break;
	case CDIOC_SPINSTM:
		cdvdman_spinnom = SCECdSpinStm;
		break;
	case CDIOC_TRYCNT:
		cdvdman_trycnt = *(u_char *)argp;
		break;
	case CDIOC_SEEK:
		ret = (sceCdSeek(*(u_int *)argp) != 1) ? -EIO : 0;
		sceCdSync(CD_SYNC_TIMEOUT2);
		break;
	case CDIOC_STANDBY:
		ret = (sceCdStandby() != 1) ? -EIO : 0;
		sceCdSync(CD_SYNC_TIMEOUT_LONG);
		break;
	case CDIOC_STOP:
		ret = (sceCdStop() != 1) ? -EIO : 0;
		sceCdSync(CD_SYNC_TIMEOUT_LONG);
		break;
	case CDIOC_PAUSE:
		ret = (sceCdPause() != 1) ? -EIO : 0;
		sceCdSync(CD_SYNC_TIMEOUT2);
		break;
	case CDIOC_READCLOCK:
		ret = (sceCdReadClock(bufp) != 1) ? -EIO : 0;
		break;
	case CDIOC_GETDISKTYP:
		*(u_int *)bufp = sceCdGetDiskType();
		break;
	case CDIOC_GETERROR:
		*(u_int *)bufp = cdvdman_strmerr ? cdvdman_strmerr : sceCdGetError();
		break;
	case CDIOC_TRAYREQ:
		ret = (sceCdTrayReq(*(u_int *)argp, bufp) != 1) ? -EIO : 0;
		break;
	case CDIOC_STATUS:
		*(u_int *)bufp = sceCdStatus();
		break;
	case CDIOC_POWEROFF:
		ret = (sceCdPowerOff(bufp) != 1) ? -EIO : 0;
		break;
	case CDIOC_MMODE:
		sceCdMmode(*(u_int *)argp);
		break;
	case CDIOC_DISKRDY:
		*(u_int *)bufp = sceCdDiskReady(*(u_int *)argp);
		break;
	case CDIOC_GETTOC:
		disktype = sceCdGetDiskType();
		if (disktype == SCECdPS2CD || disktype == SCECdPS2CDDA || disktype == SCECdPSCD
		    || disktype == SCECdPSCDDA || disktype == SCECdPSCD)    /* redundant as written */
			ret = (sceCdGetToc(bufp) != 1) ? -EIO : 0;
		else
			ret = -EIO;
		break;
	case CDIOC_SETTIMEOUT:
		ret = (sceCdSetTimeout(CD_TIMEOUT_SYNC, *(u_int *)argp) != 1) ? -EIO : 0;
		break;
	case CDIOC_SPINX1:
		cdvdman_spinnom = SCECdSpinX1;
		break;
	case CDIOC_SPINX2:
		cdvdman_spinnom = SCECdSpinX2;
		break;
	case CDIOC_SPINX4:
		cdvdman_spinnom = SCECdSpinX4;
		break;
	case CDIOC_SPINX12:
		cdvdman_spinnom = SCECdSpinX12;
		break;
	case CDIOC_SPINMX:
		cdvdman_spinnom = SCECdSpinMx;
		break;
	case CDIOC_GETINTREVENTFLG:
		*(u_int *)bufp = sceCdSC(CD_SC_INTR_EVENT, &param);
		break;
	case CDIOC_APPLYSCMD:
		ret = (sceCdApplySCmd(*(u_char *)argp, (char *)argp + 4, arglen - 4, bufp) != 1) ? -EIO : 0;
		break;
	case CDIOC_STREAMINIT:
		ret = sceCdStInit(((u_int *)argp)[0], ((u_int *)argp)[1], (void *)((u_int *)argp)[2]) ? 0 : -EIO;
		break;
	default:
		printf("Un-support devctl %08x\n", cmd);
		ret = -EIO;
		break;
	}
	SignalSema(cdvdman_file_lock);
	return ret;
}

static int cdrom_lseek(iop_file_t *f, int offset, int whence)
{
	int ret;
	cdvdman_fhinfo *fh;

	ret = -EPERM;
	VERBOSE_PRINTF(1, ("fileIO SEEK\n"));
	WaitSema(cdvdman_file_lock);
	fh = &cdvdman_fhinfo_tbl[(int)f->privdata];
	switch (whence) {
	case SEEK_SET:
		ret = fh->read_pos = offset;
		break;
	case SEEK_CUR:
		ret = fh->read_pos = fh->read_pos + offset;
		break;
	case SEEK_END:
		ret = fh->read_pos = fh->file_size - offset;
		break;
	}
	if (fh->read_pos > fh->file_size)
		ret = fh->read_pos = fh->file_size;
	if (fh->fd_flags & FD_STREAM) {
		sceCdStSeekF(fh->file_lsn + ret / CD_SECTOR_BYTES);
	}
	SignalSema(cdvdman_file_lock);
	return ret;
}

static int cdrom_nulldev()
{
	printf("nulldev0 call\n");
	return -EIO;
}

static long long cdrom_nulldev64()
{
	printf("nulldev0 call\n");
	return -EIO;
}
