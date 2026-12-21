/*
 * CDVDMAN: the drive. The mechanism controller takes S-commands, which
 * answer at once through registers, and N-commands, which run on the disc
 * and end with an interrupt; the data of a read comes over DMA channel 3.
 * Over these sit the sceCd* functions of the library.
 */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <loadcore.h>
#include <kerror.h>
#include <dmacman.h>
#include "cdvdman.h"
#include <cdvdreg.h>

/* Reads that check the number of each sector before copying its data. */
#define CHECK_DVD           1
#define CHECK_UNUSED        2       /* no read sets this state */
#define CHECK_CD            3
#define CHUNK_SECTORS       64      /* the sectors of each part of such a read */
#define STEP_SECTORS        16      /* how far each retry of a part moves */
#define RETRY_STEPS         3
#define MAX_RETRIES         5
#define RECOVERY_SECTORS    32

/* Read elsewhere before retrying the requested sectors. */
enum {
	RECOVERY_IDLE,
	RECOVERY_ADVANCE,
	RECOVERY_RETRY,
	RECOVERY_FINISH
};
#define RECOVERY_BACK       80
#define RECOVERY_AHEAD      48
#define RECOVERY_MIN_LSN    97

#define READ_PARAM_BYTES    11      /* LSN, count, retries, speed and sector format */
#define DMA_BLOCKS(bytes, words) ((bytes) / (4 * (words)))
#define SCMD_TIMEOUT_MS     500
#define SCMD_POLL_US        2000
#define SCMD_POLL_LIMIT     2500
#define CONFIG_BYTES        15      /* one block, excluding its checksum */
#define MECHA_VERSION_ERROR 0x80
#define SCMD_UNSUPPORTED    256
#define SCMD_TRIES          1       /* the tries of an S-command whose reply has the wrong size */

int cdvdman_clk_flg = 0;            /* the clock could be read at the start */
int cdvdman_cd36key = 0;
int cdvdman_ee_rpc_fno = 0;         /* the RPC function of cdvdfsv running, 0 if none */
int cdvdman_mmode = 0;              /* the media sceCdMmode() allows */
volatile int cdvdman_last_cmdfunc = 0;      /* the function of the last command, SCECdFunc* */

/* the version of the mechanism controller is at least ... */
int cdvdman_minver_10700 = 0;
int cdvdman_minver_20200 = 0;
int cdvdman_minver_20400 = 0;
int cdvdman_minver_20800 = 0;
int cdvdman_emudvd9 = 0;            /* it can stand for a dual layer disc with two discs */
int cdvdman_minver_30601 = 0;
int cdvdman_minver_50000 = 0;

u_char *cdvdman_ptoc;
int cdvdman_scmd_event_id;
u_char *cdvdman_temp_buffer_ptr;
int cdvdman_sfile_event_id;
int cdvdman_ncmd_efid;
int cdvdman_fio_fsv_efid;
int cdvdman_interrupts_efid;
int cdvdman_unused;                       /* unused, but part of the layout */
void (*cdvdman_command_cb)(int);
void *cdvdman_poff_data;
void (*cdvdman_cdstm0_cb)(int);
sceCdCLOCK cdvdman_startup_clock;
void (*cdvdman_poweroff_func)(void *);
void (*cdvdman_cdstm1_cb)(int);
volatile int cdvdman_current_command;       /* the function of the command running, SCECdFunc* */

volatile cdvdman_internal cdvdman_istruct;

static u_char cdvdman_gap[16];      /* unused, but part of the layout */
static int cdvdman_readptr;          /* the sectors of the read in progress that have arrived */
static SysClock cdvdman_read_timeout;
static SysClock cdvdman_ncmd_timeout;
static void *cdvdman_readbuf;
static int cdvdman_config_numblocks; /* the blocks of the configuration area opened */

static int intrh_dma_3(void *userdata);
static int cdvdman_intr_cb(cdvdman_internal *s);
static void cdvdman_write_scmd(cdvdman_internal *s);
static void Read2intrCDVD(int checked_read);
static u_char cdvdman_syncdec(int decflag, int decxor, int shift, u_int data);
static int read_cdvd_cb(cdvdman_internal *state);
static int cdvdman_ncmd_sender_0C(int mode, u_int flags, u_int lsn);
static int cdvdman_isdvd(void);
static int sceCdRead0_Rty(u_int lsn, u_int nsec, void *buf, sceCdRMode *mode, int ncmd, int batch_sectors,
    cdvd_dma3_callback callback);

static int cdvdman_initcfg(void)
{
	int i;
	u_char m_version[SCMD_REPLY_SIZE];
	u_int eflag;
	u_int mvored;

	eflag = 0;
	i = 0;
	while (!sceCdMV(m_version, &eflag) && (eflag & MECHA_VERSION_ERROR)) {
		if (i > 100)
			return 0;
		vDelayThread(2000);
		i++;
		VERBOSE_KPRINTF(1, ("_sceCdMV error\n"));
	}
	mvored = m_version[3];
	mvored |= m_version[2] << 8;
	mvored |= m_version[1] << 16;
	cdvdman_emudvd9 = m_version[2] & 1;
	VERBOSE_KPRINTF(1, ("Mecacon %02x %02x %02x %02x\n", m_version[0], m_version[1], m_version[2], m_version[3]));
	if (mvored >= 0x10700)
		cdvdman_minver_10700 = 1;
	else
		cdvdman_minver_10700 = 0;
	if (mvored >= 0x20200)
		cdvdman_minver_20200 = 1;
	else
		cdvdman_minver_20200 = 0;
	if (mvored >= 0x20400)
		cdvdman_minver_20400 = 1;
	else
		cdvdman_minver_20400 = 0;
	if (mvored >= 0x20800)
		cdvdman_minver_20800 = 1;
	else
		cdvdman_minver_20800 = 0;
	if (mvored > 0x30600)
		cdvdman_minver_30601 = 1;
	else
		cdvdman_minver_30601 = 0;
	if (mvored >= 0x50000)
		cdvdman_minver_50000 = 1;
	else
		cdvdman_minver_50000 = 0;
	return 1;
}

/* the kernel calls that differ inside an interrupt handler */
int vSetAlarm(SysClock *clock, u_int (*handler)(void *), void *common)
{
	if (QueryIntrContext())
		return iSetAlarm(clock, handler, common);
	else
		return SetAlarm(clock, handler, common);
}

int vCancelAlarm(u_int (*handler)(void *), void *common)
{
	if (QueryIntrContext())
		return iCancelAlarm(handler, common);
	else
		return CancelAlarm(handler, common);
}

int vSignalSema(int semid)
{
	if (QueryIntrContext())
		return iSignalSema(semid);
	else
		return SignalSema(semid);
}

int vSetEventFlag(int evfid, u_long bitpattern)
{
	if (QueryIntrContext())
		return iSetEventFlag(evfid, bitpattern);
	else
		return SetEventFlag(evfid, bitpattern);
}

int vClearEventFlag(int evfid, u_long bitpattern)
{
	if (QueryIntrContext())
		return iClearEventFlag(evfid, bitpattern);
	else
		return ClearEventFlag(evfid, bitpattern);
}

int vReferEventFlagStatus(int evfid, struct EventFlagInfo *info)
{
	if (QueryIntrContext())
		return iReferEventFlagStatus(evfid, info);
	else
		return ReferEventFlagStatus(evfid, info);
}

int vDelayThread(int usec)
{
	if (QueryIntrContext())
		return 0;
	return DelayThread(usec);
}

static u_int read_timeout_alarm_cb(void *userdata)
{
	SysClock *clock = userdata;
	int read_timeout;

	read_timeout = clock->low / IOP_TICKS_PER_MS;
	Kprintf("Read Time Out %d(msec)\n", read_timeout);
	sceCdSC(CD_SC_READ_TIMEOUT, &read_timeout);
	return !sceCdBreak();
}

void *sceCdCallback(void (*func)(int))
{
	void *old;
	u_long efbits;

	if (sceCdSync(CD_SYNC_CHECK)
	    || PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	old = cdvdman_command_cb;
	cdvdman_command_cb = func;
	vSetEventFlag(cdvdman_ncmd_efid, 1);
	return old;
}

void *sceCdPOffCallback(void (*func)(void *), void *addr)
{
	void *old;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	old = cdvdman_poweroff_func;
	cdvdman_poweroff_func = func;
	cdvdman_poff_data = addr;
	CpuResumeIntr(oldstat);
	return old;
}

int sceCdstm0Cb(void (*func)(int))
{
	cdvdman_cdstm0_cb = func;
	return 0;
}

int sceCdstm1Cb(void (*func)(int))
{
	cdvdman_cdstm1_cb = func;
	return 0;
}

/* the end of an N-command */
static int cdvdman_intr_cb(cdvdman_internal *s)
{
	void (*callback)(int);
	volatile int dummy;     /* unused, but part of the layout */
	sceCdRMode cdrmode;
	int oldstate;
	int retry_speed;
	u_int sectors;

	dummy = s->wait_flag = s->next_wait_flag;
	iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE | INTR_EF_STREAM | INTR_EF_NCMD_DONE);
	DisableIntr(INUM_DMA_3, &oldstate);
	cdvdman_istruct.sync_error = 0;
	if (s->last_error == SCECdErEOM)
		s->last_error = SCECdErNO;
	VERBOSE_KPRINTF(1,
	    ("Intr call func_num: %d Err= %02x OnTout= %d\n", cdvdman_current_command, s->last_error,
	        s->last_read_timeout));
	dummy = s->stream_flag;
	if (!s->scmd_flag)
		cdvdman_write_scmd(s);
	if (((s->last_error == SCECdErREAD && cdvdman_current_command == SCECdFuncRead)
	        || (s->last_error == SCECdErABRT && s->last_read_timeout && cdvdman_last_cmdfunc == SCECdFuncRead))
	    && !cdvdman_minver_20200 && !s->stream_flag && !s->dvd_flag && !s->recover_status
	    && s->read_mode.trycount != 1) {
		if (s->dec_mode_set) {
			s->dec_mode_last_set = 1;
		} else {
			VERBOSE_KPRINTF(1, ("dec mode 0x00\n"));
			s->retry_reads = RECOVERY_SECTORS / (s->read_chunk ? s->read_chunk : s->read_sectors);
			s->retry_reads = s->retry_reads ? s->retry_reads + 1 : 1;
			s->recovery_lsn = (s->read_lsn >= RECOVERY_MIN_LSN)
			    ? s->read_lsn - RECOVERY_BACK
			    : s->read_lsn + s->read_sectors + RECOVERY_AHEAD;
			sectors = s->read_chunk ? s->read_chunk : s->read_sectors;
			s->read_mode.spindlctrl = CD_RETRY_SPIN;
			if (!sceCdRead0_Rty(s->recovery_lsn, sectors, s->read_buf, &s->read_mode, (u_char)s->command, 0,
			        0)) {
				s->last_error = SCECdErREAD;
				s->recover_status = RECOVERY_IDLE;
			} else {
				s->last_error = SCECdErNO;
				s->recovery_lsn += s->read_sectors;
				s->retry_reads--;
				s->recover_status = !s->retry_reads ? RECOVERY_RETRY : RECOVERY_ADVANCE;
				return 1;
			}
		}
	}
	VERBOSE_KPRINTF(1, ("Recover_Stat:%d\n", s->recover_status));
	retry_speed = CDVDreg_RETRYSPD & CDVD_RETRY_SPEED;
	if (retry_speed && (s->last_error == SCECdErREAD || (s->last_error == SCECdErABRT && s->last_read_timeout))
	    && !s->recover_status && !s->stream_flag && cdvdman_current_command != CD_FUNC_READ_ALT
	    && cdvdman_current_command != SCECdFuncReadCDDA && (u_int)(s->read_mode.trycount - 1) >= 4) {
		if (s->dec_mode_set) {
			s->dec_mode_last_set = 2;
		} else {
			VERBOSE_KPRINTF(1, ("dec mode 0x01\n"));
			cdrmode.trycount = s->read_mode.trycount;
			cdrmode.datapattern = s->read_mode.datapattern;
			cdrmode.spindlctrl = retry_speed + CD_RETRY_BASE;
			if (sceCdRead0_Rty(s->read_lsn, s->read_sectors, s->read_buf, &cdrmode, (u_char)s->command,
			        s->read_chunk, s->read_callback)) {
				s->last_error = SCECdErNO;
				return 1;
			}
			s->last_error = SCECdErREAD;
		}
	}
	s->last_read_timeout = 0;
	switch (s->recover_status) {
	case RECOVERY_ADVANCE:
		sectors = s->read_chunk ? s->read_chunk : s->read_sectors;
		if (s->last_error != SCECdErNO
		    || !sceCdRead0_Rty(s->recovery_lsn, sectors, s->read_buf, &s->read_mode, (u_char)s->command, 0,
		        0)) {
			s->last_error = SCECdErREAD;
			s->recover_status = RECOVERY_IDLE;
		} else {
			s->last_error = SCECdErNO;
			s->recovery_lsn += s->read_sectors;
			s->retry_reads--;
			s->recover_status = !s->retry_reads ? RECOVERY_RETRY : RECOVERY_ADVANCE;
			return 1;
		}
		break;
	case RECOVERY_RETRY:
		if (!sceCdRead0(s->read_lsn, s->read_sectors, s->read_buf, &s->read_mode, s->read_chunk,
		        s->read_callback)) {
			s->last_error = SCECdErREAD;
			s->recover_status = RECOVERY_IDLE;
		} else {
			s->last_error = SCECdErNO;
			s->recover_status = RECOVERY_FINISH;
			return 1;
		}
		break;
	case RECOVERY_FINISH:
		s->recover_status = RECOVERY_IDLE;
		break;
	}
	if (s->dec_state != CD_DECODE_OFF)
		sceCdDecSet(0, 0, 0);
	if ((s->checked_read == CHECK_DVD || s->checked_read == CHECK_CD) && !s->use_toc) {
		VERBOSE_KPRINTF(1, ("call Read2intrCDVD()\n"));
		Read2intrCDVD(s->checked_read);
	}
	if (s->dec_state == CD_DECODE_ONCE)
		s->dec_state = CD_DECODE_OFF;
	if (s->stream_flag == CD_STREAM_IOP && !s->use_toc && !s->checked_read) {
		if (cdvdman_cdstm0_cb)
			cdvdman_cdstm0_cb(1);
		else
			VERBOSE_KPRINTF(1, ("Intr func0 no seting"));
	}
	if (s->stream_flag == CD_STREAM_EE && !s->use_toc && !s->checked_read) {
		if (cdvdman_cdstm1_cb)
			cdvdman_cdstm1_cb(1);
		else
			VERBOSE_KPRINTF(1, ("Intr func1 no seting"));
	}
	if (!s->checked_read)
		cdvdman_readptr = 0;
	VERBOSE_KPRINTF(1,
	    ("Intr call user callback func_addr %08x num %d flg %d\n", cdvdman_command_cb, cdvdman_current_command,
	        s->checked_read));
	callback = cdvdman_command_cb;
	if (!callback)
		goto clear_command;
	if (cdvdman_current_command && !s->checked_read && !s->use_toc) {
		int cmdfunc = cdvdman_current_command;

		cdvdman_current_command = 0;
		if (cmdfunc == SCECdFuncReadDVD || cmdfunc == CD_FUNC_READ_ALT)
			cmdfunc = SCECdFuncRead;
		callback(cmdfunc);
	}
	if (!cdvdman_command_cb) {
clear_command:
		cdvdman_current_command = 0;
	}
	return 1;
}

/* the interrupt of the drive */
static int intrh_cdrom(void *userdata)
{
	cdvdman_internal *s = userdata;
	volatile cdvdman_internal *drive = userdata;
	volatile u_char error;
	struct EventFlagInfo efinfo;

	error = s->last_error = CDVDreg_ERROR;
	s->next_wait_flag = s->wait_flag;
	s->last_error = error;
	if (CDVDreg_PWOFF & CDVD_INTR_NCMD) {
		if (CDVDreg_READY & CDVD_READY_ERROR) {
			drive->next_wait_flag = -1;
			drive->next_wait_flag = -1; /* redundant as written */
		} else {
			drive->next_wait_flag = 1;
			drive->next_wait_flag = 1; /* redundant as written */
		}
		CDVDreg_PWOFF = CDVD_INTR_NCMD;
	} else if (CDVDreg_PWOFF & CDVD_INTR_POWEROFF) {
		CDVDreg_PWOFF = CDVD_INTR_POWEROFF;
		iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_FSV_POWEROFF);
		iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_POWEROFF);
		if (cdvdman_poweroff_func) {
			cdvdman_poweroff_func(cdvdman_poff_data);
			return 1;
		}
		goto done;
	} else {
		drive->next_wait_flag = 1;
		drive->next_wait_flag = 1; /* redundant as written */
		s->ncmd_intr_count++;
		drive->ncmd_intr_count++;
		CDVDreg_PWOFF = CDVD_INTR_OTHER;
	}
	iReferEventFlagStatus(cdvdman_interrupts_efid, &efinfo);
	if (!(efinfo.currPattern & INTR_EF_DMA_DONE) && !s->last_error) {
		s->drive_interrupt_pending = 1;
		return 1;
	}
	return cdvdman_intr_cb(userdata);
done:
	return 1;
}

#define DVD_LAYER_FLAGS     14
#define DVD_LAYER_MASK      0x60
#define DVD_TRACK_PATH      0x10
#define DVD_LAYER_OFFSET    16
#define MASTER_SECTOR       14
#define MASTER_ID_OFFSET    104
#define MASTER_ID_BYTES     20
#define MASTER_DISC_NUMBER  133
#define MASTER_DUAL(toc)    ((toc)[131] == 2 && ((toc)[132] & 2))

/* the first sector of the second layer, from the TOC of a DVD */
static u_int cdvdman_l1start(const u_char *toc)
{
	u_int lsn;

	lsn = toc[23] + (toc[22] << 8) + (toc[21] << 16);
	lsn -= DVD_PSN_BASE;
	return lsn + 1;
}

int DvdDual_infochk(void)
{
	u_char *toc;

	if (QueryIntrContext() || (!cdvdman_mediactl(MEDIA_DUAL) && cdvdman_istruct.opo_or_para != DVD_LAYER_UNKNOWN))
		return 1;
	toc = cdvdman_ptoc;
	cdvdman_istruct.use_toc = 1;
	if (!cdvdman_gettoc(toc)) {
		cdvdman_istruct.use_toc = 0;
		cdvdman_istruct.opo_or_para = DVD_LAYER_UNKNOWN;
		return 0;
	}
	cdvdman_istruct.use_toc = 0;
	cdvdman_istruct.layer_1_lsn = cdvdman_l1start(toc);
	if (toc[DVD_LAYER_FLAGS] & DVD_LAYER_MASK)
		cdvdman_istruct.opo_or_para =
		    (toc[DVD_LAYER_FLAGS] & DVD_TRACK_PATH) ? DVD_OPPOSITE_TRACK : DVD_PARALLEL_TRACK;
	else
		cdvdman_istruct.opo_or_para = DVD_SINGLE_LAYER;
	if (cdvdman_istruct.dual_layer_emulation) {
		VERBOSE_KPRINTF(1, ("CDVD:DualEmuON\n"));
		cdvdman_istruct.layer_1_lsn = cdvdman_istruct.current_dvd_lsn;
		cdvdman_istruct.opo_or_para = DVD_SINGLE_LAYER;
	}
	VERBOSE_KPRINTF(1,
	    ("DvdDual_info: %02x  Layer1_LSN:%d opo_or_para %d\n", toc[DVD_LAYER_FLAGS], cdvdman_istruct.layer_1_lsn,
	        cdvdman_istruct.opo_or_para));
	return 1;
}

static char *cdvdman_masterdisc_header = "PlayStation Master Disc";
static u_char cdvdman_ncmd = CDVD_NCMD_READ;   /* the last N-command sent */
static int cdvdman_chmedia = 0;
static int cdvdman_chflags[MEDIA_CLIENTS] = { 1, 1, 1, 1 };
static int retry_step = 0;
static int cdvdman_retries = 0;

/* Adjusts second-layer sector numbers. In dual-layer emulation, asks
   for the other disc when the requested sector is on it. */
u_int sceCdLsnDualChg(u_int lsn)
{
	int layer_disk_needed;
	u_int change_lsn;
	sceCdRMode cdrmode;
	u_int traychk;
	int i;
	int read0_result;
	u_char *toc;

	layer_disk_needed = 2;
	if (!cdvdman_isdvd() || !DvdDual_infochk())
		return lsn;
	if (!cdvdman_istruct.dual_layer_emulation) {
		change_lsn = lsn;
		if (cdvdman_istruct.opo_or_para != DVD_SINGLE_LAYER && lsn >= cdvdman_istruct.layer_1_lsn)
			change_lsn = lsn - DVD_LAYER_OFFSET;
		VERBOSE_KPRINTF(1, ("CDVD: sceCdLsnDualChg lsn %d: change lsn %d\n", lsn, change_lsn));
		return change_lsn;
	}
	if (!cdvdman_istruct.current_dvd && lsn >= cdvdman_istruct.current_dvd_lsn)
		layer_disk_needed = 1;
	if (cdvdman_istruct.current_dvd && lsn < cdvdman_istruct.current_dvd_lsn)
		layer_disk_needed = 0;
	if (layer_disk_needed == 2) {
		if (cdvdman_istruct.current_dvd)
			change_lsn = lsn - cdvdman_istruct.current_dvd_lsn;
		else
			change_lsn = lsn;
		VERBOSE_KPRINTF(1, ("CDVD: sceCdLsnDualChg lsn %d: change lsn %d\n", lsn, change_lsn));
		return change_lsn;
	}
	if (QueryIntrContext())
		return lsn;
	VERBOSE_KPRINTF(0, ("CDVD: Exchange it for the Layer_%d_Disk Please.\n", layer_disk_needed));
	while (!sceCdTrayReq(SCECdTrayOpen, &traychk))
		;
	cdrmode.trycount = 0;
	cdrmode.spindlctrl = SCECdSpinStm;
	cdrmode.datapattern = SCECdSecS2048;
	cdvdman_istruct.use_toc = 1;
	toc = cdvdman_ptoc;
	do {
		if (cdvdman_isdvd()) {
			read0_result = sceCdRead0(MASTER_SECTOR, 1, toc, &cdrmode, 0, 0);
			sceCdSync(CD_SYNC_TIMEOUT);
			if (cdvdman_istruct.last_error != SCECdErNO && !read0_result) {
				VERBOSE_KPRINTF(1,
				    ("CDVD: LsnDualChg Read Error %02x, %d\n", cdvdman_istruct.last_error, 0));
				continue;
			}
			for (i = 0; i < MASTER_ID_BYTES; i++) {
				if (toc[i + MASTER_ID_OFFSET] != cdvdman_masterdisc_header[i])
					break;
			}
			if (i != MASTER_ID_BYTES || !MASTER_DUAL(toc)) {
				VERBOSE_KPRINTF(0, ("CDVD: Not Master Disk %s\n", &toc[i + MASTER_ID_OFFSET]));
				while (!sceCdTrayReq(SCECdTrayOpen, &traychk))
					;
				continue;
			}
			if (layer_disk_needed != toc[MASTER_DISC_NUMBER]) {
				VERBOSE_KPRINTF(0, ("CDVD: Layer_%d Disk not Found\n", layer_disk_needed));
				VERBOSE_KPRINTF(0,
				    ("CDVD: Exchange it for the Layer_%d_Disk Please.\n", layer_disk_needed));
				if (!cdvdman_istruct.current_dvd && lsn >= cdvdman_istruct.current_dvd_lsn)
					layer_disk_needed = 1;
				while (!sceCdTrayReq(SCECdTrayOpen, &traychk))
					;
			} else {
				cdvdman_istruct.current_dvd = layer_disk_needed;
				layer_disk_needed = 2;
			}
		} else
			DelayThread(16000);
	} while (layer_disk_needed != 2);
	if (cdvdman_istruct.current_dvd)
		change_lsn = lsn - cdvdman_istruct.current_dvd_lsn;
	else
		change_lsn = lsn;
	cdvdman_istruct.use_toc = 0;
	VERBOSE_KPRINTF(1, ("CDVD: sceCdLsnDualChg lsn %d: change lsn %d\n", lsn, change_lsn));
	return change_lsn;
}

int sceCdReadDvdDualInfo(int *on_dual, u_int *layer1_start)
{
	int read0_result;
	int i;
	u_char *toc;
	sceCdRMode cdrmode;

	*on_dual = 0;
	*layer1_start = 0;
	cdvdman_istruct.dual_layer_emulation = 0;
	if (!cdvdman_emudvd9) {
		if (!DvdDual_infochk())
			return 0;
		*on_dual = cdvdman_istruct.opo_or_para != DVD_SINGLE_LAYER;
		*layer1_start = cdvdman_istruct.layer_1_lsn;
		return 1;
	}
	if (!cdvdman_isdvd())
		return 1;
	toc = cdvdman_ptoc;
	cdrmode.trycount = 0;
	cdrmode.spindlctrl = SCECdSpinStm;
	cdrmode.datapattern = SCECdSecS2048;
	read0_result = sceCdRead0(MASTER_SECTOR, 1, toc, &cdrmode, 0, 0);
	sceCdSync(CD_SYNC_TIMEOUT);
	if (cdvdman_istruct.last_error != SCECdErNO && !read0_result) {
		VERBOSE_KPRINTF(1, ("CDVD: ReadDvdDualInfo Read Error %02x, %d\n", cdvdman_istruct.last_error, 0));
		return 0;
	}
	for (i = 0; i < MASTER_ID_BYTES; i++) {
		if (toc[i + MASTER_ID_OFFSET] != cdvdman_masterdisc_header[i])
			break;
	}
	if (i != MASTER_ID_BYTES) {
		if (!DvdDual_infochk())
			return 0;
		*on_dual = cdvdman_istruct.opo_or_para != DVD_SINGLE_LAYER;
		*layer1_start = cdvdman_istruct.layer_1_lsn;
		return 1;
	}
	if (!MASTER_DUAL(toc))
		return 1;
	cdvdman_istruct.current_dvd = toc[MASTER_DISC_NUMBER];
	cdvdman_istruct.current_dvd_lsn = toc[134] + (toc[135] << 8) + (toc[136] << 16) + (toc[137] << 24) + 1;
	cdvdman_istruct.opo_or_para = DVD_SINGLE_LAYER;
	cdvdman_istruct.layer_1_lsn = cdvdman_istruct.current_dvd_lsn;
	cdvdman_istruct.dual_layer_emulation = 1;
	*on_dual = 1;
	*layer1_start = cdvdman_istruct.layer_1_lsn;
	VERBOSE_KPRINTF(1,
	    ("sceCdReadDvdDualInfo():Cur_Disk %d layer1_start %d\n", cdvdman_istruct.current_dvd,
	        cdvdman_istruct.current_dvd_lsn));
	return 1;
}

/* the system control of the library, for cdvdfsv, cdvdstm and the cdrom device */
int sceCdSC(int code, int *param)
{
	bootmode_t *bootmode;
	u_long efbits;

	if (code == CD_SC_SCMD_EVENT) {
		return cdvdman_scmd_event_id;
	} else if (code == CD_SC_DUAL_LSN) {
		return sceCdLsnDualChg(*param);
	} else if (code == CD_SC_CHECK_DUAL) {
		return DvdDual_infochk();
	} else if (code == CD_SC_READ_TIMEOUT) {
		cdvdman_istruct.last_read_timeout = *param;
		return 0;
	} else if (code == CD_SC_STM_TIMEOUT) {
		return cdvdman_stream_timeout;
	} else if (code == CD_SC_VERBOSE_ADDR) {
		*param = (int)&cdvdman_verbose;
		return 0xff;
	} else if (code == CD_SC_SYNC_TIMEOUT) {
		return cdvdman_sync_timeout;
	} else if (code == CD_SC_STATE_ADDR) {
		*param = (int)&cdvdman_istruct;
		return 0xff;
	} else if (code == CD_SC_BOOT_MODE) {
		bootmode = QueryBootMode(BOOT_MODE_RESET);
		if (bootmode) {
			switch (RESET_KIND(bootmode->value)) {
			case RESET_HARD:
			case RESET_SOFT:
			case RESET_UPDATE:
				cdvdman_mmode = 0xff;
				break;
			case RESET_UPDATE_DONE:
				cdvdman_mmode = 0;
				break;
			}
		}
		return 1;
	} else if (code == CD_SC_NOP) {
		return 1;
	} else if (code == CD_SC_INTR_EVENT) {
		return cdvdman_interrupts_efid;
	} else if (code == CD_SC_EE_RPC) {
		if (*param)
			WaitEventFlag(cdvdman_fio_fsv_efid, 1, WEF_AND | WEF_CLEAR, &efbits);
		else
			SetEventFlag(cdvdman_fio_fsv_efid, 1);
		cdvdman_ee_rpc_fno = *param;
		VERBOSE_KPRINTF(2, ("EE_ncmd_working code= %d\n", cdvdman_ee_rpc_fno));
		return cdvdman_ee_rpc_fno;
	} else if (code == CD_SC_VERSION) {
		return Module.version;
	} else if (code == CD_SC_SPIN_CTRL) {
		cdvdman_spinctl = *param;
		return 1;
	} else if (code == CD_SC_CD36KEY) {
		return cdvdman_cd36key;
	} else if (code == CD_SC_READ2_FLAG) {
		return cdvdman_istruct.checked_read;
	} else if (code == CD_SC_SET_ERROR) {
		cdvdman_istruct.last_error = *(u_char *)param;
		return cdvdman_istruct.last_error;
	} else {
		volatile int *stream = &cdvdman_istruct.stream_flag;

		*param = cdvdman_istruct.last_error;
		if (code != CD_SC_GET_STREAM) {
			*stream = code;
			*stream = code; /* redundant as written */
		}
		return *stream;
	}
}

static void cdvdman_5f94(void)
{}

void cdvdman_init(void)
{
	bootmode_t *bootmode;
	u_int i;
	int scres;
	u_int stat;
	int ret;

	cdvdman_command_cb = 0;
	cdvdman_poweroff_func = 0;
	cdvdman_current_command = 0;
	cdvdman_istruct.drive_interrupt_pending = 0;
	RegisterIntrHandler(INUM_CDROM, HTYPE_C, intrh_cdrom, (void *)&cdvdman_istruct);
	RegisterIntrHandler(INUM_DMA_3, HTYPE_C, intrh_dma_3, (void *)&cdvdman_istruct);
	EnableIntr(INUM_CDROM);
	sceCdSC(CD_SC_BOOT_MODE, &scres);
	i = dmac_get_dpcr() | DPCR_DMA3_EN;
	dmac_set_dpcr(i);
	dmac_ch_set_chcr(IOP_DMAC_CDVD, 0);
	if (CDVDreg_PWOFF & CDVD_INTR_POWEROFF)
		CDVDreg_PWOFF = CDVD_INTR_POWEROFF;
	if (CDVDreg_PWOFF & CDVD_INTR_NCMD)
		CDVDreg_PWOFF = CDVD_INTR_NCMD;
	cdvdman_clk_flg = sceCdReadClock(&cdvdman_startup_clock) && !cdvdman_startup_clock.stat;
	cdvdman_initcfg();
	bootmode = QueryBootMode(BOOT_MODE_MACHINE);
	cdvdman_istruct.no_dec_flag = bootmode && (bootmode->value & 0xfffc) == MACHINE_T10K;
	do {
		ret = sceCdCancelPOffRdy(&stat);
		if (!ret || stat)
			DelayThread(16000);
		i++;
	} while (i <= 60 && (!ret || stat)); /* NOTE: bug: i still holds DPCR, so retries are skipped. */
}

#define RESET_COMMAND_FLAGS()                   \
    do {                                        \
        cdvdman_istruct.wait_flag = 1;          \
        cdvdman_istruct.scmd_flag = 1;          \
    } while (0)

#define RESET_READ_STATUS(timeout)                       \
    do {                                                 \
        cdvdman_istruct.last_error = SCECdErNO;          \
        (timeout) = &cdvdman_istruct.last_read_timeout;  \
    } while (0)

int sceCdInit(int mode)
{
	volatile int *timeout;
	int oldstat;
	u_char ready;
	u_char last;

	VERBOSE_PRINTF(1, ("sceCdInit called mode= %d\n", mode));
	switch (mode) {
	case SCECdEXIT:
		sceCdSync(CD_SYNC_WAIT);
		VERBOSE_PRINTF(1, ("Cdvdman Exit\n"));
		DisableIntr(INUM_CDROM, &oldstat);
		ReleaseIntrHandler(INUM_CDROM);
		DisableIntr(INUM_DMA_3, &oldstat);
		ReleaseIntrHandler(INUM_DMA_3);
		break;
	case SCECdINIT:
	case SCECdINoD:
	default:
		VERBOSE_PRINTF(1, ("Cdvdman Init\n"));
		cdvdman_istruct.checked_read = 0;
		cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift = CD_DECODE_OFF;
		sceCdDecSet(0, 0, 0);
		cdvdman_init();
		break;
	}
	if (mode == SCECdINIT) {
		last = 0;
		VERBOSE_PRINTF(1, ("sceCdInit Ready check start.\n"));
		do {
			ready = CDVDreg_READY;
			vDelayThread(10000);
			if (ready != last) {
				last = ready;
				VERBOSE_PRINTF(1, ("sceCdInit Dev5 Status %x\n", ready));
			}
		} while ((ready & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY);
		VERBOSE_PRINTF(1, ("sceCdInit Ready check end.\n"));
		RESET_COMMAND_FLAGS();
		RESET_READ_STATUS(timeout);
	} else {
		RESET_COMMAND_FLAGS();
		RESET_READ_STATUS(timeout);
	}
	*timeout = 0;
	cdvdman_spinctl = -1;
	SetEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE | INTR_EF_STREAM | INTR_EF_NCMD_DONE);
	SetEventFlag(cdvdman_ncmd_efid, 1);
	SetEventFlag(cdvdman_scmd_event_id, 1);
	SetEventFlag(cdvdman_sfile_event_id, 1);
	return 1;
}

/* Sends sdlen bytes with the S-command and copies rdlen reply bytes to rdata.
 * Returns 1 on success, 0 on failure. */
static int set_prev_command(u_char cmd, const char *sdata, int sdlen, char *rdata, int rdlen, int check_sef)
{
	int i;
	int delay;
	u_long efbits;

	if (check_sef == 1 && PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	cdvdman_istruct.scmd = cmd;
	cdvdman_istruct.sdlen = sdlen;
	cdvdman_istruct.rdlen = rdlen;
	for (i = 0; i < sdlen; i++)
		cdvdman_istruct.scmd_sd[i] = sdata[i]; /* NOTE: bug: no check against SCMD_PARAM_SIZE. */
	if (cdvdman_istruct.wait_flag) {
		cdvdman_istruct.scmd_flag = 1;
		cdvdman_write_scmd((cdvdman_internal *)&cdvdman_istruct);
	} else if (QueryIntrContext()) {
		while ((dmac_ch_get_chcr(IOP_DMAC_CDVD) & DMAC_CHCR_TR) && !cdvdman_istruct.wait_flag)
			VERBOSE_KPRINTF(1, ("set_prev_command: DMA Wait\n"));
		cdvdman_istruct.scmd_flag = 1;
		cdvdman_write_scmd((cdvdman_internal *)&cdvdman_istruct);
	} else {
		cdvdman_istruct.scmd_flag = 0;
	}
	for (i = 0, delay = 1; i < SCMD_TIMEOUT_MS && !cdvdman_istruct.scmd_flag; i += delay) {
		vDelayThread(1000 * delay);
		if ((i & 1) && delay < 16)
			delay *= 2;
	}
	if (i >= SCMD_TIMEOUT_MS) {
		cdvdman_istruct.scmd_flag = 1;
		if (check_sef == 1)
			vSetEventFlag(cdvdman_scmd_event_id, 1);
		return 0;
	}
	for (i = 0; i < rdlen; i++)
		rdata[i] = cdvdman_istruct.scmd_rd[i];
	if (check_sef == 1)
		vSetEventFlag(cdvdman_scmd_event_id, 1);
	return (u_char)cdvdman_istruct.scmd;
}

/* Runs the S-command set up in s, waiting for its reply. */
static void cdvdman_write_scmd(cdvdman_internal *s)
{
	int i;
	int j;
	int k;
	int overflow;
	volatile u_char dummy;
	char rdptr[64];

	for (i = 0; i < SCMD_TRIES; i++) {
		if (CDVDreg_SDATAIN & CDVD_SDATAIN_BUSY) {
			s->scmd_flag = 1;
			s->scmd = 0;
			return;
		}
		do
			dummy = CDVDreg_SDATAOUT;
		while (!(CDVDreg_SDATAIN & CDVD_SDATAIN_EMPTY));
		for (j = 0; j < s->sdlen; j++)
			CDVDreg_SDATAIN = s->scmd_sd[j];
		CDVDreg_SCOMMAND = s->scmd;
		dummy = CDVDreg_SCOMMAND;
		j = 0;
		if (QueryIntrContext()) {
			while (CDVDreg_SDATAIN & CDVD_SDATAIN_BUSY) {
				if (j > 12500000) {
					s->scmd_flag = 1;
					s->scmd = 0;
					return;
				}
				j++;
			}
		} else {
			while (CDVDreg_SDATAIN & CDVD_SDATAIN_BUSY) {
				DelayThread(100);
				if (j > 50000) {
					s->scmd_flag = 1;
					s->scmd = 0;
					return;
				}
				j++;
			}
		}
		for (j = 0, overflow = 0; !(CDVDreg_SDATAIN & CDVD_SDATAIN_EMPTY); j++) {
			if (j >= s->rdlen) {
				VERBOSE_KPRINTF(1, ("Prev Cmd Result Over Flow\n"));
				overflow = 1;
				break;
			}
			rdptr[j] = CDVDreg_SDATAOUT;
		}
		if ((!overflow && j >= s->rdlen) || s->rdlen == SCMD_REPLY_SIZE)
			break;
		VERBOSE_KPRINTF(1, ("Prev Cmd Result Illegal Size Try count:%d\n", i));
	}
	if (i == SCMD_TRIES) {
		s->scmd_flag = 1;
		s->scmd = 0;
		return;
	}
	for (k = 0; k < SCMD_REPLY_SIZE; k++)
		s->scmd_rd[k] = 0;
	if (s->rdlen != SCMD_REPLY_SIZE) {
		for (k = 0; k < s->rdlen; k++)
			s->scmd_rd[k] = rdptr[k];
	} else {
		for (k = 0; k < j; k++)
			s->scmd_rd[k] = rdptr[k];
	}
	s->scmd_flag = 1;
	s->scmd = 1;
}

/* Runs an S-command directly, without going through set_prev_command(). */
static int cdvdman_send_scmd2(u_char cmd, const void *sdata, int sdlen, void *rdata, int rdlen, int check_sef)
{
	int i;
	int j;
	int k;
	int overflow;
	volatile u_char dummy;
	char rdstart[64];
	u_long efbits;

	if (check_sef == 1 && PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	for (i = 0; i < SCMD_TRIES; i++) {
		if (CDVDreg_SDATAIN & CDVD_SDATAIN_BUSY) {
			if (check_sef == 1)
				vSetEventFlag(cdvdman_scmd_event_id, 1);
			return 0;
		}
		do
			dummy = CDVDreg_SDATAOUT;
		while (!(CDVDreg_SDATAIN & CDVD_SDATAIN_EMPTY));
		for (j = 0; j < sdlen; j++)
			CDVDreg_SDATAIN = ((u_char *)sdata)[j];
		CDVDreg_SCOMMAND = cmd;
		dummy = CDVDreg_SCOMMAND;
		while (CDVDreg_SDATAIN & CDVD_SDATAIN_BUSY)
			DelayThread(100);
		for (j = 0, overflow = 0; !(CDVDreg_SDATAIN & CDVD_SDATAIN_EMPTY); j++) {
			if (j >= rdlen) {
				VERBOSE_KPRINTF(1, ("Prev Cmd Result Over Flow\n"));
				overflow = 1;
				break;
			}
			rdstart[j] = CDVDreg_SDATAOUT;
		}
		if ((!overflow && j >= rdlen) || rdlen == SCMD_REPLY_SIZE)
			break;
		VERBOSE_KPRINTF(1, ("Prev Cmd Result Illegal Size Try count:%d\n", i));
		while (!(CDVDreg_SDATAIN & CDVD_SDATAIN_20))
			dummy = CDVDreg_SDATAOUT;
		for (k = 0; k < SCMD_REPLY_SIZE - rdlen; k++)
			dummy = CDVDreg_SDATAOUT;
	}
	if (i == SCMD_TRIES) {
		if (check_sef == 1)
			vSetEventFlag(cdvdman_scmd_event_id, 1);
		return 0;
	}
	for (k = 0; k < rdlen; k++)
		((char *)rdata)[k] = rdstart[k]; /* NOTE: bug: short replies can leave the tail unset. */
	if (check_sef == 1)
		vSetEventFlag(cdvdman_scmd_event_id, 1);
	return 1;
}

int sceCdApplySCmd(u_char cmd, const void *in, u_int in_size, void *out)
{
	int i;

	for (i = 0; !set_prev_command(cmd, in, in_size, out, SCMD_REPLY_SIZE, 1); i++) {
		DelayThread(SCMD_POLL_US);
		if (i > SCMD_POLL_LIMIT) {
			Kprintf("CDVD: set_prev_command TIMEOUT 5(SEC)\n");
			return 0;
		}
	}
	DelayThread(SCMD_POLL_US);
	return 1;
}

int sceCdApplySCmd2(u_char cmd, const void *in, u_int in_size, void *out)
{
	int i;

	for (i = 0; !cdvdman_send_scmd2(cmd, in, in_size, out, SCMD_REPLY_SIZE, 1); i++) {
		DelayThread(SCMD_POLL_US);
		if (i > SCMD_POLL_LIMIT) {
			Kprintf("CDVD: set_prev_command TIMEOUT 5(SEC)\n");
			return 0;
		}
	}
	return 1;
}

int sceCdBreak(void)
{
	u_long efbits;

	if (PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	VERBOSE_KPRINTF(1,
	    ("Break call: read2_flg= %d func= %d lsn= %d csec= %d nsec= %d\n", cdvdman_istruct.checked_read,
	        cdvdman_current_command, cdvdman_istruct.lsn, cdvdman_istruct.sectors_done,
	        cdvdman_istruct.total_sectors));
	cdvdman_istruct.last_error = SCECdErABRT;
	cdvdman_istruct.thread_id = GetThreadId();
	if (cdvdman_istruct.dec_state != CD_DECODE_OFF) {
		cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift = CD_DECODE_OFF;
		sceCdDecSet(0, 0, 0);
	}
	cdvdman_istruct.recover_status = RECOVERY_IDLE;
	if (QueryIntrContext()) {
		iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE | INTR_EF_STREAM | INTR_EF_NCMD_DONE);
		iCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
	} else {
		SetEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE | INTR_EF_STREAM | INTR_EF_NCMD_DONE);
		CancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
	}
	if (!cdvdman_istruct.wait_flag) {
		if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY) {
			VERBOSE_KPRINTF(1, ("cdvd: NonInter END\n"));
			cdvdman_istruct.wait_flag = 1;
		}
		cdvdman_last_cmdfunc = cdvdman_current_command;
		cdvdman_current_command = SCECdFuncBreak;
		CDVDreg_ABORT = 1;
		VERBOSE_KPRINTF(1, ("cdvd: Abort command On\n"));
	}
	vSetEventFlag(cdvdman_ncmd_efid, 1);
	return 1;
}

static u_int ncmd_timeout_alarm_cb(void *userdata)
{
	SysClock *clock = userdata;

	Kprintf("Cmd Time Out %d(msec)\n", clock->low / IOP_TICKS_PER_MS);
	clock->low = 0;
	return 0;
}

/* the end of a DMA transfer of channel 3 */
static int intrh_dma_3(void *userdata)
{
	cdvdman_internal *s = userdata;
	int ret;
	int oldstate;
	u_int sectors;
	volatile u_int dummy;

	s->dma3_param.msectors -= s->dma3_param.csectors;
	ret = s->dma3_param.callback ? s->dma3_param.callback(s) : 1;
	s->dma3sec += s->dma3_param.csectors;
	sectors = s->read_chunk;
	if (s->dma3_param.msectors < sectors)
		sectors = s->dma3_param.msectors;
	s->dma3_param.csectors = sectors;
	if (ret) {
		if (!s->dma3_param.msectors) {
			DisableIntr(INUM_DMA_3, &oldstate);
			iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_DMA_DONE);
		} else {
			dmac_ch_set_chcr(IOP_DMAC_CDVD, 0);
			dummy = dmac_ch_get_chcr(IOP_DMAC_CDVD);
			dmac_ch_set_madr(IOP_DMAC_CDVD, (u_int)s->dma3_param.maddress);
			dmac_ch_set_bcr(IOP_DMAC_CDVD,
			    ((s->dma3_param.blkcount * s->dma3_param.csectors) << 16) | s->dma3_param.blkwords);
			dmac_ch_set_chcr(IOP_DMAC_CDVD, CDVD_DMA_CHCR_START);
			dummy = dmac_ch_get_chcr(IOP_DMAC_CDVD);
			iClearEventFlag(cdvdman_interrupts_efid, ~INTR_EF_DMA_DONE);
		}
	}
	if (!s->dma3_param.msectors && s->drive_interrupt_pending) {
		cdvdman_intr_cb(userdata);
		s->drive_interrupt_pending = 0;
	}
	return 1;
}

/* Sets up the DMA transfer of the data of the next N-command. */
static void cdvdman_setdma3(cdvd_dma3_param *dma3_param)
{
	volatile u_int dummy = 0;

	if (dmac_ch_get_chcr(IOP_DMAC_CDVD) & DMAC_CHCR_TR)
		CDVDreg_ABORT = 1;
	memcpy((void *)&cdvdman_istruct.dma3_param, dma3_param, sizeof(cdvd_dma3_param));
	cdvdman_istruct.dma3sec = 0;
	dmac_ch_set_chcr(IOP_DMAC_CDVD, 0);
	dummy = dmac_ch_get_chcr(IOP_DMAC_CDVD);
	if (dma3_param->csectors) {
		vClearEventFlag(cdvdman_interrupts_efid, ~INTR_EF_DMA_DONE);
		EnableIntr(INUM_DMA_3);
	}
	CDVDreg_HOWTO = dma3_param->howto;
	dmac_ch_set_madr(IOP_DMAC_CDVD, (u_int)dma3_param->maddress);
	if (dma3_param->csectors)
		dmac_ch_set_bcr(IOP_DMAC_CDVD,
		    ((dma3_param->blkcount * dma3_param->csectors) << 16) | dma3_param->blkwords);
	else
		dmac_ch_set_bcr(IOP_DMAC_CDVD, (dma3_param->blkcount << 16) | dma3_param->blkwords);
	dmac_ch_set_chcr(IOP_DMAC_CDVD, CDVD_DMA_CHCR_START);
	dummy = dmac_ch_get_chcr(IOP_DMAC_CDVD);
}

/* Starts N-command ncmd with ndlen bytes of parameters, func being the SCECdFunc* the
   callback is given at its end; 0 if it could be started, -1 if not. */
static int cdvdman_send_ncmd(u_char ncmd, const void *ndata, int ndlen, int func, cdvd_dma3_param *dma3_param,
    int check_cb)
{
	int i;
	volatile u_char dummy;
	volatile u_char disktype;
	u_long efbits;

	if (check_cb == 1 && PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return -1;
	if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY || !cdvdman_istruct.wait_flag
	    || (cdvdman_istruct.checked_read == CHECK_DVD && ncmd != CDVD_NCMD_READDVD)
	    || (cdvdman_istruct.checked_read == CHECK_UNUSED && ncmd != CDVD_NCMD_READ)) { /* redundant as written */
		if (check_cb == 1)
			vSetEventFlag(cdvdman_ncmd_efid, 1);
		VERBOSE_KPRINTF(1, ("set_cd_commnad Error  stat %02x\n", CDVDreg_READY));
		return -1;
	}
	cdvdman_iocache = 0;
	if (dma3_param)
		cdvdman_setdma3(dma3_param);
	cdvdman_current_command = func;
	disktype = CDVDreg_TYPE;
	if (!cdvdman_minver_10700 && cdvdman_ncmd == CDVD_NCMD_READ && ncmd != CDVD_NCMD_NOP && ncmd != cdvdman_ncmd
	    && ncmd != CDVD_NCMD_READCDDA && ncmd != CDVD_NCMD_READFULL && ncmd != CDVD_NCMD_READDVD
	    && (disktype != SCECdCDDA || ncmd == CDVD_NCMD_STOP)) {
		cdvdman_ncmd_timeout.hi = 0;
		cdvdman_ncmd_timeout.low = MSEC_TO_SYSCLOCK(3000);
		vSetAlarm(&cdvdman_ncmd_timeout, ncmd_timeout_alarm_cb, &cdvdman_ncmd_timeout);
		while (CDVDreg_STATUS != SCECdStatPause) {
			VERBOSE_KPRINTF(1, ("Read Pause 1 chk status 0x%02x\n", CDVDreg_STATUS));
			if (!cdvdman_ncmd_timeout.low) {
				cdvdman_ncmd = ncmd;
				if (check_cb == 1)
					vSetEventFlag(cdvdman_ncmd_efid, 1);
				Kprintf("Time Out Pause WAIT set_cd_commnad\n");
				return -1;
			}
			vDelayThread(1000);
		}
		vCancelAlarm(ncmd_timeout_alarm_cb, &cdvdman_ncmd_timeout);
	}
	cdvdman_ncmd = ncmd;
	if (cdvdman_istruct.dec_state != CD_DECODE_OFF)
		sceCdDecSet(cdvdman_istruct.dec_shift != 0, 1, cdvdman_istruct.dec_shift);
	cdvdman_istruct.last_read_timeout = 0;
	cdvdman_istruct.command = ncmd;
	cdvdman_istruct.last_error = SCECdErNO;
	cdvdman_istruct.wait_flag = 0;
	cdvdman_istruct.wait_flag = 0; /* redundant as written */
	cdvdman_istruct.thread_id = GetThreadId();
	if (QueryIntrContext())
		iClearEventFlag(cdvdman_interrupts_efid, ~INTR_EF_NCMD_DONE);
	else
		ClearEventFlag(cdvdman_interrupts_efid, ~INTR_EF_NCMD_DONE);
	for (i = 0; i < ndlen; i++)
		CDVDreg_NDATAIN = ((u_char *)ndata)[i];
	CDVDreg_NCOMMAND = ncmd;
	dummy = CDVDreg_NCOMMAND;
	if (check_cb == 1)
		vSetEventFlag(cdvdman_ncmd_efid, 1);
	return 0;
}

int sceCdApplyNCmd(u_char cmd, const void *in, u_int in_size)
{
	VERBOSE_KPRINTF(1, ("Apply NCmd call cmd= 0x%02x\n", cmd));
	while (cdvdman_send_ncmd(cmd, in, in_size, 0, 0, 1) < 0)
		vDelayThread(2000);
	sceCdSync(CD_SYNC_TIMEOUT_LONG);
	return 1;
}

int sceCdCheckCmd(void)
{
	return cdvdman_istruct.wait_flag;
}

/* Whether the disc may have changed since the last call with this code. */
int cdvdman_mediactl(int code)
{
	int ret;
	int tray;
	int i;
	u_long efbits;
	int rdata;

	rdata = 0;
	if (PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	tray = CDVDreg_TRAY & CDVD_TRAY_CHANGED;
	if (tray != cdvdman_chmedia) {
		for (i = 0; i < MEDIA_CLIENTS; i++)
			cdvdman_chflags[i] = i != code;
		ret = 1;
	} else {
		ret = 1;
		if (cdvdman_chflags[code]) /* NOTE: bug: MEDIA_DUAL indexes past the array into retry_step */
			cdvdman_chflags[code] = 0;
		else
			ret = 0;
	}
	if ((CDVDreg_STATUS & SCECdStatShellOpen) != tray) {
		while (!set_prev_command(CDVD_SCMD_TRAYSTAT, NULL, 0, (char *)&rdata, 1, 0) || rdata)
			vDelayThread(4000);
	}
	cdvdman_chmedia = CDVDreg_TRAY & CDVD_TRAY_CHANGED;
	vSetEventFlag(cdvdman_scmd_event_id, 1);
	return ret;
}

int sceCdGetError(void)
{
	if (cdvdman_istruct.last_error != SCECdErNO)
		VERBOSE_KPRINTF(1, ("sceCdGetError: 0x%02x\n", cdvdman_istruct.last_error));
	return cdvdman_istruct.last_error;
}

static int cdvdman_get_last_command(void)
{
	return (u_char)cdvdman_istruct.command;
}

int sceCdNop(void)
{
	return cdvdman_send_ncmd(CDVD_NCMD_NOP, NULL, 0, 0, NULL, 1) >= 0;
}

static int cdvdman_ncmd_sender_01(void)
{
	return cdvdman_send_ncmd(CDVD_NCMD_01, NULL, 0, 0, NULL, 1) >= 0;
}

int sceCdStandby(void)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];

	switch (CDVDreg_TYPE) {
	case SCECdPSCD:
	case SCECdPSCDDA:
	case SCECdPS2CD:
	case SCECdPS2CDDA:
		ndata[0] = PVD_SECTOR;
		ndata[4] = 1;
		ndata[9] = 1;
		dma3_param.howto = CDVD_DMA_MODE(32);
		dma3_param.blkwords = 32;
		dma3_param.blkcount = DMA_BLOCKS(CD_SECTOR_BYTES, 32);
		ndata[3] = 0;
		ndata[2] = 0;
		ndata[1] = 0;
		ndata[7] = 0;
		ndata[6] = 0;
		ndata[5] = 0;
		ndata[8] = 0;
		ndata[10] = SCECdSecS2048;
		dma3_param.csectors = 0;
		dma3_param.msectors = 0;
		dma3_param.callback = NULL;
		dma3_param.maddress = cdvdman_ptoc;
		return cdvdman_send_ncmd(CDVD_NCMD_READ, ndata, sizeof(ndata), SCECdFuncStandby, &dma3_param, 1) >= 0;
	default:
		return cdvdman_send_ncmd(CDVD_NCMD_STANDBY, NULL, 0, SCECdFuncStandby, NULL, 1) >= 0;
	}
}

int sceCdStop(void)
{
	return cdvdman_send_ncmd(CDVD_NCMD_STOP, NULL, 0, SCECdFuncStop, NULL, 1) >= 0;
}

int sceCdPause(void)
{
	return cdvdman_send_ncmd(CDVD_NCMD_PAUSE, NULL, 0, SCECdFuncPause, NULL, 1) >= 0;
}

static int cdvdman_ncmd_sender_0B(void)
{
	char ndata[READ_PARAM_BYTES];

	ndata[0] = 1;
	return cdvdman_send_ncmd(CDVD_NCMD_0B, ndata, 1, 0, NULL, 1) >= 0;
}

/* Reads the TOC of the disc into toc. */
int cdvdman_gettoc(u_char *toc)
{
	cdvd_dma3_param dma3_param;
	char ndata[1];

	switch (CDVDreg_TYPE) {
	case SCECdPSCD:
	case SCECdPSCDDA:
	case SCECdPS2CD:
	case SCECdPS2CDDA:
	case SCECdCDDA:
		dma3_param.howto = CDVD_DMA_MODE(32);
		dma3_param.blkwords = 32;
		dma3_param.blkcount = DMA_BLOCKS(CD_TOC_BYTES, 32);
		dma3_param.maddress = toc;
		dma3_param.msectors = 0;
		dma3_param.csectors = 0;
		dma3_param.callback = NULL;
		break;
	case SCECdPS2DVD:
	case SCECdDVDVR:
	case SCECdDVDV:
		dma3_param.howto = CDVD_DMA_MODE(4);
		dma3_param.blkwords = 4;
		dma3_param.blkcount = DMA_BLOCKS(DVD_TOC_BYTES, 4);
		dma3_param.maddress = toc;
		dma3_param.msectors = 0;
		dma3_param.csectors = 0;
		dma3_param.callback = NULL;
		break;
	default:
		return 0;
	}
	ndata[0] = 0;
	if (cdvdman_send_ncmd(CDVD_NCMD_GETTOC, ndata, sizeof(ndata), SCECdFuncGetToc, &dma3_param, 1) < 0)
		return 0;
	sceCdSync(CD_SYNC_WAIT);
	if (cdvdman_minver_10700 && !sceCdPause())
		return 0;
	sceCdSync(CD_SYNC_WAIT);
	return 1;
}

u_int sceCdGetReadPos(void)
{
	int sector_sizes[3] = { CD_SECTOR_BYTES, CD_SUBHEADER_BYTES, CD_RAW_BYTES };

	if (!cdvdman_istruct.recover_status || cdvdman_istruct.recover_status == RECOVERY_FINISH) {
		if (cdvdman_istruct.checked_read)
			return cdvdman_readptr * sector_sizes[cdvdman_istruct.pattern];
		if (cdvdman_current_command == SCECdFuncRead)
			return dmac_ch_get_madr(IOP_DMAC_CDVD) - (u_int)cdvdman_readbuf;
	}
	return 0;
}

/* the speed parameter of a read N-command for SCECdSpin* */
static int cdvdman_speedctl(u_int spindlctrl, int dvdflag)
{
	int speed;

	switch (spindlctrl) {
	case SCECdSpinStm:
		speed = dvdflag ? 2 : 4;
		break;
	case SCECdSpinNom:
		speed = dvdflag ? 0x83 : 0x85;
		break;
	case SCECdSpinX1:
	case CD_RETRY_BASE + 1:
		speed = 1;
		break;
	case SCECdSpinX2:
		speed = 2;
		break;
	case SCECdSpinX4:
		speed = dvdflag ? 2 : 3;
		break;
	case SCECdSpinX12:
		speed = dvdflag ? 3 : 4;
		break;
	case CD_SPIN_DVD4_CD2:
		speed = dvdflag ? 4 : 2;
		break;
	case SCECdSpinNm2:
		speed = 0x40;
		break;
	case SCECdSpinMx:
		speed = dvdflag ? 3 : 5;
		break;
	case CD_RETRY_BASE + 4:
		speed = dvdflag ? 0x82 : 0x84;
		break;
	case CD_RETRY_BASE + 2:
		speed = 0x82;
		break;
	case CD_RETRY_SPIN:
		speed = dvdflag ? 0x82 : 0x83;
		break;
	default:
		speed = dvdflag ? 0x83 : 0x85;
		break;
	}
	return speed;
}

static int cdvdman_isdvd(void)
{
	switch (CDVDreg_TYPE) {
	case SCECdPSCD:
	case SCECdPSCDDA:
	case SCECdPS2CD:
	case SCECdPS2CDDA:
	case SCECdCDDA:
		return 0;
	case SCECdPS2DVD:
	case SCECdDVDVR:
	case SCECdDVDV:
		return 1;
	default:
		return 0;
	}
}

/* Retry the read from lsn with a DMA interrupt every batch_sectors sectors. */
static int sceCdRead0_Rty(u_int lsn, u_int nsec, void *buf, sceCdRMode *mode, int ncmd, int batch_sectors,
    cdvd_dma3_callback callback)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];
	int blocks;

	cdvdman_readbuf = buf;
	VERBOSE_KPRINTF(1,
	    ("sceCdRead0_Rty Lsn:%d nsec:%d dintrnsec %d func %08x\n", lsn, nsec, batch_sectors, callback));
	*(u_int *)&ndata[0] = lsn;
	*(u_int *)&ndata[4] = nsec;
	ndata[8] = mode->trycount;
	ndata[9] = cdvdman_speedctl(mode->spindlctrl, cdvdman_isdvd());
	dma3_param.csectors = batch_sectors;
	dma3_param.callback = callback;
	dma3_param.msectors = nsec;
	dma3_param.maddress = buf;
	blocks = dma3_param.csectors ? 1 : nsec;
	if (ncmd == CDVD_NCMD_READ) {
		ndata[10] = mode->datapattern;
		switch (mode->datapattern) {
		case SCECdSecS2328:
			dma3_param.blkwords = 6;
			dma3_param.blkcount = blocks * DMA_BLOCKS(CD_SUBHEADER_BYTES, 6);
			dma3_param.howto = CDVD_DMA_MODE(6);
			break;
		case SCECdSecS2340:
			dma3_param.blkwords = 15;
			dma3_param.blkcount = blocks * DMA_BLOCKS(CD_RAW_BYTES, 15);
			dma3_param.howto = CDVD_DMA_MODE(15);
			break;
		case SCECdSecS2048:
		default:
			dma3_param.blkwords = 32;
			dma3_param.blkcount = blocks * DMA_BLOCKS(CD_SECTOR_BYTES, 32);
			dma3_param.howto = CDVD_DMA_MODE(32);
			break;
		}
		if (cdvdman_send_ncmd(CDVD_NCMD_READ, ndata, sizeof(ndata), SCECdFuncRead, &dma3_param, 0) < 0)
			return 0;
	} else if (ncmd == CDVD_NCMD_READDVD) {
		dma3_param.howto = CDVD_DMA_MODE(12);
		dma3_param.blkwords = 12;
		dma3_param.blkcount = nsec
		    * DMA_BLOCKS(DVD_RAW_BYTES, 12); /* NOTE: bug: batch setup multiplies this by csectors again. */
		ndata[10] = 0;
		if (cdvdman_send_ncmd(CDVD_NCMD_READDVD, ndata, sizeof(ndata), SCECdFuncReadDVD, &dma3_param, 0) < 0)
			return 0;
	} else
		return 0;
	return 1;
}

int sceCdRead0(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode, int batch_sectors, cdvd_dma3_callback callback)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];
	u_long efbits;
	int dvd;
	int blocks;

	if (PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	VERBOSE_KPRINTF(1,
	    ("DVD/CD sceCdRead0 sec %d num %d spin %d trycnt %d dptn %d adr %08x\n", lsn, sectors, mode->spindlctrl,
	        mode->trycount, mode->datapattern, buf));
	cdvdman_readbuf = buf;
	dma3_param.csectors = batch_sectors ? (sectors >= batch_sectors ? batch_sectors : sectors) : 0;
	dma3_param.callback = callback;
	dma3_param.msectors = sectors;
	blocks = batch_sectors ? 1 : sectors;
	switch (mode->datapattern) {
	case SCECdSecS2328:
		dma3_param.blkwords = 6;
		dma3_param.blkcount = blocks * DMA_BLOCKS(CD_SUBHEADER_BYTES, 6);
		dma3_param.howto = CDVD_DMA_MODE(6);
		break;
	case SCECdSecS2340:
		dma3_param.blkwords = 15;
		dma3_param.blkcount = blocks * DMA_BLOCKS(CD_RAW_BYTES, 15);
		dma3_param.howto = CDVD_DMA_MODE(15);
		break;
	case SCECdSecS2048:
	default:
		dma3_param.blkwords = 32;
		dma3_param.blkcount = blocks * DMA_BLOCKS(CD_SECTOR_BYTES, 32);
		dma3_param.howto = CDVD_DMA_MODE(32);
		break;
	}
	cdvdman_istruct.dvd_flag = dvd = cdvdman_isdvd();
	memcpy((void *)&cdvdman_istruct.read_mode, mode, sizeof(sceCdRMode));
	cdvdman_istruct.read_callback = callback;
	cdvdman_istruct.read_chunk = dma3_param.csectors;
	*(u_int *)&ndata[0] = cdvdman_istruct.read_lsn = lsn;
	*(u_int *)&ndata[4] = cdvdman_istruct.read_sectors = sectors;
	ndata[8] = mode->trycount;
	ndata[9] = cdvdman_speedctl(mode->spindlctrl, dvd);
	ndata[10] = mode->datapattern;
	dma3_param.maddress = cdvdman_istruct.read_buf = buf;
	VERBOSE_KPRINTF(1, ("Read Command call\n"));
	if (cdvdman_send_ncmd(CDVD_NCMD_READ, ndata, sizeof(ndata), SCECdFuncRead, &dma3_param, 0) < 0) {
		vSetEventFlag(cdvdman_ncmd_efid, 1);
		return 0;
	}
	vSetEventFlag(cdvdman_ncmd_efid, 1);
	return 1;
}

#define SECTOR_BYTE(state, offset) \
    cdvdman_syncdec((state)->dec_state, (state)->check_version, (state)->dec_shift, cdvdman_ptoc[offset])

/* Checks the sectors of a read of cdvdman_read that have arrived in cdvdman_ptoc and copies their
   data to the buffer of the caller. */
static int read_cdvd_cb(cdvdman_internal *state)
{
	cdvdman_internal *s;
	int i;
	int raw_size;
	int layer;
	u_int sector_lsn;
	int expected_lsn;
	u_int size;
	sceCdlLOCCD cdrloc;

	layer = 0;
	s = state;
	raw_size = 0;
	for (i = 0; i < s->dma3_param.csectors; i++) {
		if (s->checked_read == CHECK_CD) {
			raw_size = CD_RAW_BYTES;
			cdrloc.minute = SECTOR_BYTE(s, i * CD_RAW_BYTES);
			cdrloc.second = SECTOR_BYTE(s, i * CD_RAW_BYTES + 1);
			cdrloc.sector = SECTOR_BYTE(s, i * CD_RAW_BYTES + 2);
			sector_lsn = sceCdPosToInt(&cdrloc);
		} else {
			raw_size = DVD_RAW_BYTES;
			sector_lsn = SECTOR_BYTE(s, i * DVD_RAW_BYTES + 3);
			sector_lsn += SECTOR_BYTE(s, i * DVD_RAW_BYTES + 2) << 8;
			sector_lsn += SECTOR_BYTE(s, i * DVD_RAW_BYTES + 1) << 16;
			layer = SECTOR_BYTE(s, i * DVD_RAW_BYTES) & 1;
			sector_lsn -= DVD_PSN_BASE;
			if (s->opo_or_para != DVD_SINGLE_LAYER /* redundant as written */
			    && s->lsn + s->sectors_done + i >= s->layer_1_lsn && s->opo_or_para == DVD_PARALLEL_TRACK)
				sector_lsn += s->layer_1_lsn;
		}
		expected_lsn = s->lsn + s->sectors_done + s->dma3sec + i;
		if (sector_lsn != expected_lsn) {
			VERBOSE_KPRINTF(1,
			    ("Read_IOP Sector_ID error lsn= %d readlsn= %d layer= %d\n", expected_lsn, sector_lsn,
			        layer));
			break;
		}
	}
	if (i != s->dma3_param.csectors) {
		s->sync_error++;
	} else {
		if (s->pattern != SCECdSecS2340) {
			size = s->pattern == SCECdSecS2048 ? CD_SECTOR_BYTES : CD_SUBHEADER_BYTES;
			for (i = 0; i < s->dma3_param.csectors; i++)
				optimized_memcpy((char *)s->destination + (s->dma3sec + i) * size,
				    cdvdman_ptoc + CD_HEADER_BYTES + i * raw_size, size);
		} else {
			optimized_memcpy((char *)s->destination + CD_RAW_BYTES * s->dma3sec, cdvdman_ptoc,
			    CD_RAW_BYTES * i);
		}
		cdvdman_readptr = s->sectors_done + s->dma3sec;
	}
	return 1;
}

/* Reads sectors through cdvdman_ptoc, checking the number of each, with decflag the data
   decrypted by shift. */
static int cdvdman_read(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode, int decflag, int shift)
{
	int ret;
	int state;
	int dvd;
	u_int chunk;
	int unused;

	dvd = cdvdman_isdvd();
	if (!dvd) {
		if (mode->datapattern == SCECdSecS2328)
			return sceCdRead0(lsn, sectors, buf, mode, 0, 0);
	} else {
		if (!DvdDual_infochk())
			return 0;
		lsn = sceCdLsnDualChg(lsn);
	}
	if (cdvdman_cd36key && cdvdman_istruct.dec_state == CD_DECODE_OFF) {
		if (mode->spindlctrl == SCECdSpinNom)
			mode->spindlctrl = SCECdSpinStm;
		return sceCdRead0(lsn, sectors, buf, mode, 0, 0);
	}
	CpuSuspendIntr(&state);
	if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY || cdvdman_istruct.checked_read) {
		VERBOSE_KPRINTF(1,
		    ("sceCdRead: Double Booking error r2f= %d waf= %d\n", cdvdman_istruct.checked_read,
		        cdvdman_istruct.wait_flag));
		CpuResumeIntr(state);
		return 0;
	}
	if (decflag) {
		cdvdman_istruct.dec_shift = shift;
		cdvdman_istruct.dec_state = CD_DECODE_ON;
	}
	cdvdman_readbuf = buf;
	cdvdman_readptr = 0;
	cdvdman_istruct.lsn = lsn;
	cdvdman_istruct.sectors_done = 0;
	cdvdman_istruct.total_sectors = sectors;
	cdvdman_istruct.destination = (int)buf;
	cdvdman_istruct.pattern = SCECdSecS2048;
	cdvdman_istruct.cdrmode.trycount = mode->trycount;
	cdvdman_istruct.cdrmode.spindlctrl = mode->spindlctrl;
	cdvdman_istruct.sync_error = 0;
	if (sectors <= CHUNK_SECTORS)
		chunk = sectors;
	else if (lsn & (STEP_SECTORS - 1))
		chunk = STEP_SECTORS - (lsn & (STEP_SECTORS - 1));
	else
		chunk = CHUNK_SECTORS;
	cdvdman_istruct.chunk_sectors = chunk;
	cdvdman_read_timeout.hi = 0;
	cdvdman_read_timeout.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	vSetAlarm(&cdvdman_read_timeout, read_timeout_alarm_cb, &cdvdman_read_timeout);
	if (!dvd) {
		cdvdman_istruct.cdrmode.datapattern = SCECdSecS2340;
		cdvdman_istruct.pattern = mode->datapattern;
		cdvdman_istruct.checked_read = CHECK_CD;
		ret = sceCdRead0(lsn, chunk, cdvdman_ptoc, (sceCdRMode *)&cdvdman_istruct.cdrmode, 8, read_cdvd_cb);
		if (!ret) {
			cdvdman_istruct.last_error = SCECdErREADCFR;
			cdvdman_istruct.chunk_sectors = 0;
			cdvdman_istruct.checked_read = 0;
			if (cdvdman_istruct.dec_state != CD_DECODE_OFF) {
				cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift =
				    CD_DECODE_OFF;
				sceCdDecSet(0, 0, 0);
			}
			vCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
			CpuResumeIntr(state);
			return 0;
		}
	} else {
		cdvdman_istruct.cdrmode.datapattern = SCECdSecS2048;
		cdvdman_istruct.checked_read = CHECK_DVD;
		ret = sceCdRV(lsn, chunk, cdvdman_ptoc, mode, 8, read_cdvd_cb);
		if (!ret) {
			cdvdman_istruct.last_error = SCECdErREADCFR;
			cdvdman_istruct.chunk_sectors = 0;
			cdvdman_istruct.checked_read = 0;
			if (cdvdman_istruct.dec_state != CD_DECODE_OFF) {
				cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift =
				    CD_DECODE_OFF;
				sceCdDecSet(0, 0, 0);
			}
			vCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
			CpuResumeIntr(state);
			return 0;
		}
	}
	CpuResumeIntr(state);
	return 1;
}

int sceCdRE(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode)
{
	return cdvdman_read(lsn, sectors, buf, mode, 0, 0);
}

int sceCdRead(u_int lbn, u_int sectors, void *buf, sceCdRMode *mode)
{
	struct EventFlagInfo efinfo;
	int state;
	int ret;

	CpuSuspendIntr(&state);
	vReferEventFlagStatus(cdvdman_fio_fsv_efid, &efinfo);
	if (!(efinfo.currPattern & 1)) {
		CpuResumeIntr(state);
		return 0;
	}
	vClearEventFlag(cdvdman_fio_fsv_efid, ~1);
	CpuResumeIntr(state);
	ret = cdvdman_read(lbn, sectors, buf, mode, 0, 0);
	vSetEventFlag(cdvdman_fio_fsv_efid, 1);
	return ret;
}

/* a byte of a sector, decrypted when decflag is set */
static u_char cdvdman_syncdec(int decflag, int decxor, int shift, u_int data)
{
	if (!decflag)
		return data;
	shift %= 8;
	return (((data & 0xff) << shift) | ((data & 0xff) >> (8 - shift))) ^ decxor;
}

static int cdvdman_8af0(void)
{
	return 0;
}

/* the end of a part of a read of cdvdman_read: starts the next part, or retries a part
   with sectors out of place */
static void Read2intrCDVD(int checked_read)
{
	u_int lsn;
	u_int size;
	int ret;
	int unused;
	sceCdRMode *mode;

	iCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
	if (cdvdman_istruct.last_error != SCECdErNO || cdvdman_retries >= MAX_RETRIES) {
		if (cdvdman_istruct.last_error == SCECdErNO)
			cdvdman_istruct.last_error = SCECdErREADCF;
		cdvdman_istruct.checked_read = 0;
		cdvdman_retries = 0;
		retry_step = 0;
		cdvdman_readptr = 0;
		if (cdvdman_istruct.dec_state != CD_DECODE_OFF)
			cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift =
			    CD_DECODE_OFF;
		return;
	}
	mode = (sceCdRMode *)&cdvdman_istruct.cdrmode;
	if (cdvdman_istruct.sync_error) {
		if (!retry_step) {
			cdvdman_retries++;
			retry_step = RETRY_STEPS;
		}
		cdvdman_istruct.sync_error = 0;
		lsn = cdvdman_istruct.lsn + cdvdman_istruct.sectors_done;
		if (lsn < RETRY_STEPS * STEP_SECTORS)
			lsn += STEP_SECTORS * (retry_step - 1);
		else
			lsn -= STEP_SECTORS * (retry_step - 1);
		if (checked_read == CHECK_CD)
			ret = sceCdRead0(lsn, cdvdman_istruct.chunk_sectors, cdvdman_ptoc, mode, 8, read_cdvd_cb);
		else
			ret = sceCdRV(lsn, cdvdman_istruct.chunk_sectors, cdvdman_ptoc, mode, 8, read_cdvd_cb);
		if (!ret) {
			VERBOSE_KPRINTF(1, ("Retry Read Fatal Error\n"));
			cdvdman_istruct.last_error = SCECdErNORDY;
			cdvdman_istruct.checked_read = 0;
			cdvdman_retries = 0;
			retry_step = 0;
			cdvdman_readptr = 0;
			if (cdvdman_istruct.dec_state != CD_DECODE_OFF)
				cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift =
				    CD_DECODE_OFF;
		} else {
			cdvdman_read_timeout.hi = 0;
			cdvdman_read_timeout.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
			iSetAlarm(&cdvdman_read_timeout, read_timeout_alarm_cb, &cdvdman_read_timeout);
		}
		if (retry_step)
			retry_step--;
	} else {
		cdvdman_retries = 0;
		if (cdvdman_istruct.pattern == SCECdSecS2340)
			size = CD_RAW_BYTES;
		else if (cdvdman_istruct.pattern == SCECdSecS2048)
			size = CD_SECTOR_BYTES;
		else
			size = CD_SUBHEADER_BYTES;
		cdvdman_istruct.destination += size * cdvdman_istruct.chunk_sectors;
		cdvdman_istruct.sectors_done += cdvdman_istruct.chunk_sectors;
		if (cdvdman_istruct.sectors_done >= cdvdman_istruct.total_sectors) {
			cdvdman_istruct.checked_read = 0;
			cdvdman_readptr = 0;
			if (cdvdman_istruct.dec_state != CD_DECODE_OFF)
				cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift =
				    CD_DECODE_OFF;
			return;
		}
		cdvdman_istruct.chunk_sectors =
		    (cdvdman_istruct.sectors_done + CHUNK_SECTORS < cdvdman_istruct.total_sectors)
		    ? CHUNK_SECTORS
		    : cdvdman_istruct.total_sectors - cdvdman_istruct.sectors_done;
		if (checked_read == CHECK_CD)
			ret = sceCdRead0(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done,
			    cdvdman_istruct.chunk_sectors, cdvdman_ptoc, mode, 8, read_cdvd_cb);
		else
			ret = sceCdRV(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done, cdvdman_istruct.chunk_sectors,
			    cdvdman_ptoc, mode, 8, read_cdvd_cb);
		if (!ret) {
			cdvdman_istruct.last_error = SCECdErNORDY;
			cdvdman_istruct.checked_read = 0;
			cdvdman_readptr = 0;
			if (cdvdman_istruct.dec_state != CD_DECODE_OFF)
				cdvdman_istruct.dec_state = cdvdman_istruct.check_version = cdvdman_istruct.dec_shift =
				    CD_DECODE_OFF;
		} else {
			cdvdman_read_timeout.hi = 0;
			cdvdman_read_timeout.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
			iSetAlarm(&cdvdman_read_timeout, read_timeout_alarm_cb, &cdvdman_read_timeout);
		}
	}
}

int sceCdReadChain(sceCdRChain *tag, sceCdRMode *mode)
{
	return 0;
}

/* Reads sectors of an audio disc with their subchannel data: flag set for the N-command
   that also reads the C2 error pointers. */
static int cdvdman_readfull(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode, int flag)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];
	int ncmd;
	int func;

	dma3_param.csectors = 0;
	dma3_param.msectors = 0;
	dma3_param.callback = NULL;
	switch (mode->datapattern) {
	case SCECdSecS2368:
		dma3_param.blkwords = 8;
		dma3_param.blkcount = sectors * DMA_BLOCKS(CDDA_SUBQ_BYTES, 8);
		dma3_param.howto = CDVD_DMA_MODE(8);
		break;
	case SCECdSecS2448:
		dma3_param.blkwords = 12;
		dma3_param.blkcount = sectors * DMA_BLOCKS(CDDA_SUBCHANNEL_BYTES, 12);
		dma3_param.howto = CDVD_DMA_MODE(12);
		break;
	case SCECdSecS2352:
	default:
		dma3_param.blkwords = 12;
		dma3_param.blkcount = sectors * DMA_BLOCKS(CDDA_BYTES, 12);
		dma3_param.howto = CDVD_DMA_MODE(12);
		break;
	}
	switch (CDVDreg_TYPE) {
	case SCECdPSCD:
	case SCECdPSCDDA:
	case SCECdPS2CD:
	case SCECdPS2CDDA:
	case SCECdCDDA:
		break;
	default:
		return 0;
	}
	ncmd = !flag ? CDVD_NCMD_READCDDA : CDVD_NCMD_READFULL;
	*(u_int *)&ndata[0] = lsn;
	*(u_int *)&ndata[4] = sectors;
	ndata[8] = mode->trycount;
	ndata[9] = cdvdman_speedctl(mode->spindlctrl, 0);
	ndata[10] = mode->datapattern;
	dma3_param.maddress = buf;
	func = !flag ? SCECdFuncReadCDDA : CD_FUNC_READ_FULL;
	return cdvdman_send_ncmd(ncmd, ndata, sizeof(ndata), func, &dma3_param, 1) >= 0;
}

int sceCdReadCDDA(u_int lbn, u_int sectors, void *buf, sceCdRMode *mode)
{
	return cdvdman_readfull(lbn, sectors, buf, mode, 0);
}

int sceCdReadFull(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode)
{
	return cdvdman_minver_20800 ? cdvdman_readfull(lsn, sectors, buf, mode, 1)
	                            : cdvdman_readfull(lsn, sectors, buf, mode, 0);
}

int sceCdRV(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode, int batch_sectors, cdvd_dma3_callback callback)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];
	u_long efbits;
	int blocks;

	if (CDVDreg_TYPE != SCECdPS2DVD
	    || PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	VERBOSE_KPRINTF(1,
	    ("RV read: sec %d num %d spin %d trycnt %d  addr %08x\n", lsn, sectors, mode->spindlctrl, mode->trycount,
	        buf));
	cdvdman_readbuf = buf;
	cdvdman_istruct.dvd_flag = cdvdman_isdvd();
	memcpy((void *)&cdvdman_istruct.read_mode, mode, sizeof(sceCdRMode));
	*(u_int *)&ndata[0] = cdvdman_istruct.read_lsn = lsn;
	*(u_int *)&ndata[4] = cdvdman_istruct.read_sectors = sectors;
	ndata[8] = mode->trycount;
	ndata[9] = cdvdman_speedctl(mode->spindlctrl, cdvdman_istruct.dvd_flag);
	ndata[10] = 0;
	cdvdman_istruct.read_chunk = dma3_param.csectors =
	    batch_sectors ? (sectors >= batch_sectors ? batch_sectors : sectors) : 0;
	blocks = batch_sectors ? 1 : sectors;
	dma3_param.howto = CDVD_DMA_MODE(12);
	dma3_param.blkwords = 12;
	dma3_param.blkcount = blocks * DMA_BLOCKS(DVD_RAW_BYTES, 12);
	dma3_param.maddress = cdvdman_istruct.read_buf = buf;
	dma3_param.msectors = sectors;
	dma3_param.callback = callback;
	cdvdman_istruct.read_callback = callback;
	if (cdvdman_send_ncmd(CDVD_NCMD_READDVD, ndata, sizeof(ndata), SCECdFuncReadDVD, &dma3_param, 0) < 0) {
		vSetEventFlag(cdvdman_ncmd_efid, 1);
		return 0;
	}
	vSetEventFlag(cdvdman_ncmd_efid, 1);
	return 1;
}

int sceCdSeek(u_int lbn)
{
	if (cdvdman_isdvd()) {
		if (!DvdDual_infochk())
			return 0;
		lbn = sceCdLsnDualChg(lbn);
	}
	return cdvdman_send_ncmd(CDVD_NCMD_SEEK, &lbn, sizeof(lbn), SCECdFuncSeek, NULL, 1) >= 0;
}

/* Reads the version of the mechanism controller: *stat gets its bit 7. */
int sceCdMV(u_char *buffer, u_int *stat)
{
	int ret;
	char rdata[4];
	char wdata[1];

	wdata[0] = CDVD_SUBCMD_VERSION;
	ret = set_prev_command(CDVD_SCMD_SUBCMD, wdata, sizeof(wdata), rdata, sizeof(rdata), 1);
	*stat = (u_char)rdata[0] & MECHA_VERSION_ERROR; /* NOTE: bug: timeout leaves rdata unset. */
	VERBOSE_KPRINTF(1,
	    ("MECACON Version 0x%02x,0x%02x,0x%02x,0x%02x\n", (u_char)rdata[0], (u_char)rdata[1], (u_char)rdata[2],
	        (u_char)rdata[3]));
	rdata[0] &= 0x7f;
	memcpy(buffer, rdata, sizeof(rdata));
	return ret;
}

int cdvdman_scmd_sender_03_30(u_char *buf, u_int *status)
{
	int ret;
	char rdata[SCMD_REPLY_SIZE];
	char wdata[2];

	wdata[0] = CDVD_SUBCMD_TRAYSTAT;
	wdata[1] = 2;
	ret = set_prev_command(CDVD_SCMD_SUBCMD, wdata, sizeof(wdata), rdata, 2, 1);
	*status = (u_char)rdata[0];
	*buf = rdata[1];
	return ret;
}

int sceCdReadSUBQ(void *buffer, u_int *stat)
{
	int ret;
	u_char i;
	u_char min, sec, sector;
	u_char min2, sec2, sector2;
	char rdata[11];
	u_long efbits;

	if (PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	CDVDreg_SUBQ_CTRL = 0;
	ret = cdvdman_send_scmd2(CDVD_SCMD_READSUBQ, NULL, 0, rdata, sizeof(rdata), 0);
	memcpy(buffer, &rdata[1], sizeof(rdata) - 1);
	for (i = 0; i < 10; i++) {
		min = CDVDreg_SUBQ_MIN;
		sec = CDVDreg_SUBQ_SEC;
		sector = CDVDreg_SUBQ_SECTOR;
		min2 = CDVDreg_SUBQ_MIN;
		sec2 = CDVDreg_SUBQ_SEC;
		sector2 = CDVDreg_SUBQ_SECTOR;
		if (min == min2 && sec == sec2 && sector == sector2)
			break;
	}
	if (i != 10) {
		((u_char *)buffer)[9] = min;
		((u_char *)buffer)[8] = sec;
		((u_char *)buffer)[7] = sector;
	}
	*stat = (u_char)rdata[0];
	vSetEventFlag(cdvdman_scmd_event_id, 1);
	return ret;
}

int sceCdMmode(int media)
{
	cdvdman_mmode = media;
	return 1;
}

int sceCdCancelPOffRdy(u_int *stat)
{
	char wdata[1];

	*stat = 0;
	return cdvdman_minver_20400 ? set_prev_command(CDVD_SCMD_CANCELPOFFRDY, wdata, 0, (char *)stat, 1, 1) : 1;
}

int sceCdPowerOff(u_int *stat)
{
	int ret;
	u_int traychk;

	*stat = 0;
	VERBOSE_KPRINTF(1, ("sceCdPowerOff Call\n"));
	while (sceCdStatus() & SCECdStatShellOpen) {
		sceCdTrayReq(SCECdTrayClose, &traychk);
		vDelayThread(250000);
	}
	ret = set_prev_command(CDVD_SCMD_POWEROFF, NULL, 0, (char *)stat, 1, 1);
	cdvdman_istruct.power_flag = ret != 0;
	return ret;
}

int sceCdCtrlADout(int mode, u_int *stat)
{
	*stat = 0;
	DelayThread(SCMD_POLL_US);
	VERBOSE_KPRINTF(1, ("Audio Digital Out: Set param %d\n", mode));
	return set_prev_command(CDVD_SCMD_ADOUT, (char *)&mode, 1, (char *)stat, 1, 1);
}

int sceCdAutoAdjustCtrl(int mode, u_int *stat)
{
	*stat = 0;
	DelayThread(SCMD_POLL_US);
	VERBOSE_KPRINTF(1, ("Auto Adjust Ctrl: Set param %d\n", mode));
	return set_prev_command(CDVD_SCMD_AUTOADJUST, (char *)&mode, 1, (char *)stat, 1, 1);
}

/* Sets the time the console wakes up at: flags 1 also sets bit 7 of the minute, flags 255 clears
   the time. */
int sceCdWriteWakeUpTime(const sceCdCLOCK *clock, u_short userdata, int flags)
{
	u_int second, minute, hour, year, month, day;
	char wdata[SCMD_PARAM_SIZE];

	if (!cdvdman_minver_30601)
		return 0;
	second = BCD2DEC(clock->second);
	minute = BCD2DEC(clock->minute);
	hour = BCD2DEC(clock->hour);
	year = BCD2DEC(clock->year);
	month = BCD2DEC(clock->month);
	day = BCD2DEC(clock->day);
	if ((second >= 60 || minute >= 60 || hour >= 24 || year >= 100 || month >= 13 || !month || day >= 32 || !day)
	    && flags != 255 && !(clock->second & 0x80) && !(clock->minute & 0x80))
		return 0;
	wdata[0] = clock->second;
	wdata[1] = clock->minute;
	wdata[2] = clock->hour;
	wdata[3] = clock->day;
	wdata[4] = clock->month;
	wdata[5] = clock->year;
	wdata[6] = userdata;
	wdata[7] = userdata >> 8;
	if (flags != 1) {
		if (flags == 255)
			wdata[0] = flags;
	} else
		wdata[1] |= 0x80;
	return set_prev_command(CDVD_SCMD_WRITEWAKEUP, wdata, 8, (char *)&clock->stat, 1,
	    1); /* NOTE: bug: writes through the const SDK parameter. */
}

int sceCdReadWakeUpTime(sceCdCLOCK *clock, u_short *userdata, u_int *wakeupreason, int *flags)
{
	int ret;
	u_char rdata[10];

	clock->year = 0;
	clock->month = 0;
	clock->day = 0;
	clock->pad = 0;
	clock->hour = 0;
	clock->minute = 0;
	clock->second = 0;
	clock->stat = 0;
	*userdata = 0;
	*wakeupreason = 0;
	*flags = 0;
	if (!cdvdman_minver_30601) {
		*wakeupreason = SCMD_UNSUPPORTED;
		ret = 1;
	} else {
		ret = set_prev_command(CDVD_SCMD_READWAKEUP, NULL, 0, (char *)rdata, sizeof(rdata), 1);
		if (ret) {
			clock->stat = rdata[0];
			clock->second = rdata[2] == 255 ? 255 : rdata[2] & 0x7f;
			clock->minute = rdata[3] & 0x7f;
			clock->hour = rdata[4];
			clock->pad = 0;
			clock->day = rdata[5];
			clock->month = rdata[6];
			clock->year = rdata[7];
			*userdata = rdata[8];
			*userdata |= rdata[9] << 8;
			*wakeupreason = rdata[1];
			*flags = (rdata[2] >> 7) << 1;
			if (rdata[3] & 0x80)
				*flags |= 1;
		}
	}
	return ret;
}

/* Splits the left-aligned reply into its top seven bits and the remaining bits. */
int sceCdSendSCmd1D(u_int *bit_count, u_int *high, u_int *low, u_int *stat)
{
	int ret;
	u_char rdata[SCMD_REPLY_SIZE];
	u_char value[4];

	*stat = 0;
	*low = 0;
	*high = 0;
	*bit_count = 0;
	if (!cdvdman_minver_50000) {
		*stat = SCMD_UNSUPPORTED;
		ret = 1;
	} else {
		ret = set_prev_command(CDVD_SCMD_1D, NULL, 0, (char *)rdata, 5, 1);
		if (ret == 1) {
			*stat = rdata[0];
			*bit_count = rdata[1];
			value[2] = rdata[2];
			value[1] = rdata[3];
			value[0] = rdata[4];
			switch (*bit_count) {
			case 20:
				*high = (*(u_int *)value >> 17) & 0x7f;
				*low = (*(u_int *)value >> 4) & 0x1fff;
				break;
			case 15:
				*high = (*(u_int *)value >> 17) & 0x7f;
				*low = (*(u_int *)value >> 9) & 0xff;
				break;
			case 12:
				*high = (*(u_int *)value >> 17) & 0x7f;
				*low = (*(u_int *)value >> 12) & 0x1f;
				break;
			default:
				return 0;
			}
		}
	}
	return ret;
}

int sceRemote2_7(u_int param, u_int *stat)
{
	int ret;
	char wdata[2];

	*stat = 0;
	if (!cdvdman_minver_50000) {
		*stat = SCMD_UNSUPPORTED;
		ret = 1;
	} else {
		wdata[0] = param;
		wdata[1] = param >> 8;
		ret = set_prev_command(CDVD_SCMD_REMOTE2_7, wdata, sizeof(wdata), (char *)stat, 1, 1);
	}
	return ret;
}

int sceCdRcBypassCtl(int mode, u_int *stat)
{
	int ret;

	*stat = 0;
	if (!cdvdman_minver_50000) {
		*stat = SCMD_UNSUPPORTED;
		ret = 1;
	} else {
		ret = set_prev_command(CDVD_SCMD_RCBYPASS, (char *)&mode, 1, (char *)stat, 1, 1);
	}
	return ret;
}

/* Reads the clock: the last one read, or a fixed time if none could be, when the drive does
   not answer. */
int sceCdReadClock(sceCdCLOCK *rtc)
{
	int ret;

	ret = set_prev_command(CDVD_SCMD_READCLOCK, NULL, 0, (char *)rtc, 8, 1);
	rtc->pad = 0;
	rtc->month &= 0x7f;
	if (!ret || rtc->stat) {
		if (cdvdman_clk_flg) {
			*rtc = cdvdman_startup_clock;
		} else {
			rtc->month = 3;
			rtc->day = 4;
			rtc->hour = 5;
			rtc->minute = 6;
			rtc->year = 0;
			rtc->second = 7;
		}
	} else {
		cdvdman_startup_clock = *rtc;
		cdvdman_clk_flg = 1;
	}
	return ret;
}

int sceCdRC(sceCdCLOCK *rtc)
{
	return set_prev_command(CDVD_SCMD_READCLOCK, NULL, 0, (char *)rtc, 8, 1);
}

int sceCdWriteClock(sceCdCLOCK *rtc)
{
	return set_prev_command(CDVD_SCMD_WRITECLOCK, (char *)&rtc->second, 7, (char *)&rtc->stat, 1, 1);
}

int sceCdTrayReq(int mode, u_int *traycnt)
{
	char wdata[1];
	u_char rdata[1];

	if (mode == SCECdTrayCheck) {
		*traycnt = cdvdman_mediactl(MEDIA_TRAY);
		VERBOSE_KPRINTF(1, ("Tray Req test = %d\n", *traycnt));
		return 1;
	}
	wdata[0] = mode;
	cdvdman_iocache = 0;
	if (set_prev_command(CDVD_SCMD_TRAYCTRL, wdata, sizeof(wdata), (char *)rdata, sizeof(rdata), 1) && !rdata[0]) {
		vDelayThread(11000);
		return 1;
	}
	return 0;
}

#define DISC_ID_LSN 75

/* Reads the 5 bytes of the key of a PlayStation 2 disc. */
int sceCdReadDiskID(u_int *id)
{
	int ret;
	u_char *disk_id = (u_char *)id;
	sceCdRMode rmode;
	char sectbuf[CD_SECTOR_BYTES];
	u_long efbits;

	disk_id[4] = 0;
	disk_id[3] = 0;
	disk_id[2] = 0;
	disk_id[1] = 0;
	disk_id[0] = 0;
	switch (CDVDreg_TYPE) {
	case SCECdPS2CD:
	case SCECdPS2CDDA:
	case SCECdPS2DVD:
		break;
	default:
		return 0;
	}
	rmode.spindlctrl = CD_RETRY_SPIN;
	rmode.datapattern = SCECdSecS2048;
	rmode.trycount = 0;
	sceCdRead0(DISC_ID_LSN, 1, sectbuf, &rmode, 0, 0);
	sceCdSync(CD_SYNC_TIMEOUT);
	if (!cdvdman_ncmd_sender_0C(0, 0, DISC_ID_LSN))
		return 0;
	sceCdSync(CD_SYNC_TIMEOUT);
	if (cdvdman_istruct.last_error != SCECdErNO)
		return 0;
	WaitEventFlag(cdvdman_scmd_event_id, 1, WEF_AND, &efbits);
	ret = 0;
	if (CDVDreg_KEYSTATE & CDVD_KEY_VALID) {
		u_char mask;

		disk_id[0] = CDVDreg_KEY(0);
		mask = CDVDreg_KEYXOR;
		disk_id[0] ^= mask;
		disk_id[1] = CDVDreg_KEY(1);
		mask = CDVDreg_KEYXOR;
		disk_id[1] ^= mask;
		disk_id[2] = CDVDreg_KEY(2);
		mask = CDVDreg_KEYXOR;
		disk_id[2] ^= mask;
		disk_id[3] = CDVDreg_KEY(3);
		mask = CDVDreg_KEYXOR;
		disk_id[3] ^= mask;
		disk_id[4] = CDVDreg_KEY(4);
		mask = CDVDreg_KEYXOR;
		disk_id[4] ^= mask;
		ret = 1;
	}
	vSetEventFlag(cdvdman_scmd_event_id, 1);
	return ret;
}

static int cdvdman_ncmd_sender_0C(int mode, u_int flags, u_int lsn)
{
	char ndata[7];

	if (mode)
		lsn = 0;
	ndata[1] = flags != 0;
	ndata[0] = mode;
	ndata[2] = (flags >> 8) != 0;
	ndata[3] = ((u_char *)&lsn)[0];
	ndata[4] = ((u_char *)&lsn)[1];
	ndata[5] = ((u_char *)&lsn)[2];
	ndata[6] = ((u_char *)&lsn)[3];
	return cdvdman_send_ncmd(CDVD_NCMD_READKEY, ndata, sizeof(ndata), 0, NULL, 1) >= 0;
}

int sceCdDecSet(u_int enable_xor, u_int enable_shift, u_int shiftval)
{
	u_char dec;

	cdvdman_cd36key = enable_shift | shiftval;
	dec = (shiftval & 7) << 4;
	if (enable_xor)
		dec |= 2;
	if (enable_shift)
		dec |= 1;
	CDVDreg_DEC = dec;
	return 1;
}

/* Opens the configuration area of the mechanism controller: block 1 only, mode 0 to read and
   1 to write nblocks blocks of 15 bytes. */
int sceCdOpenConfig(int block, int mode, int nblocks, u_int *stat)
{
	u_int wdata;

	if (block != 1)
		return 0;
	DelayThread(16000);
	wdata = (u_char)mode | (block << 8) | ((u_char)nblocks << 16);
	cdvdman_config_numblocks = nblocks;
	*stat = 0;
	return set_prev_command(CDVD_SCMD_OPENCONFIG, (char *)&wdata, 3, (char *)stat, 1, 1);
}

int sceCdCloseConfig(u_int *stat)
{
	int ret;

	*stat = 0;
	DelayThread(16000);
	ret = set_prev_command(CDVD_SCMD_CLOSECONFIG, NULL, 0, (char *)stat, 1, 1);
	cdvdman_config_numblocks = 0;
	return ret;
}

/* Reads a block of the configuration area: *stat is set when its checksum is wrong. */
static int read_config_process(char *buffer, u_int *stat)
{
	int ret;
	u_char rdata[SCMD_REPLY_SIZE];

	DelayThread(SCMD_POLL_US);
	ret = set_prev_command(CDVD_SCMD_READCONFIG, NULL, 0, (char *)rdata, SCMD_REPLY_SIZE, 0);
	*stat = (u_char)(rdata[0] + rdata[1] + rdata[2] + rdata[3] + rdata[4] + rdata[5] + rdata[6] + rdata[7]
	            + rdata[8] + rdata[9] + rdata[10] + rdata[11] + rdata[12] + rdata[13] + rdata[14])
	    != rdata[CONFIG_BYTES]; /* NOTE: bug: timeout leaves rdata unset. */
	memcpy(buffer, rdata, CONFIG_BYTES);
	return ret;
}

int sceCdReadConfig(void *buffer, u_int *stat)
{
	int i;
	u_long efbits;

	if (PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	for (i = 0; i < cdvdman_config_numblocks; i++, buffer = (char *)buffer + CONFIG_BYTES) {
		if (!read_config_process(buffer, stat)) {
			VERBOSE_KPRINTF(1, ("ReadConfig fail Command busy\n"));
			break;
		}
		if (*stat) {
			VERBOSE_KPRINTF(1, ("ReadConfig fail status: 0x%02x\n", *stat));
			break;
		}
	}
	vSetEventFlag(cdvdman_scmd_event_id, 1);
	return i;
}

/* Writes a block of the configuration area, with its checksum. */
static int write_config_process(const char *buffer, u_int *stat)
{
	const u_char *p = (const u_char *)buffer;
	u_char wdata[SCMD_PARAM_SIZE];

	DelayThread(SCMD_POLL_US);
	*stat = 0;
	memcpy(wdata, buffer, CONFIG_BYTES);
	wdata[CONFIG_BYTES] =
	    p[0] + p[1] + p[2] + p[3] + p[4] + p[5] + p[6] + p[7] + p[8] + p[9] + p[10] + p[11] + p[12] + p[13] + p[14];
	return set_prev_command(CDVD_SCMD_WRITECONFIG, (char *)wdata, SCMD_PARAM_SIZE, (char *)stat, 1, 0);
}

int sceCdWriteConfig(const void *buffer, u_int *stat)
{
	int i;
	u_long efbits;

	if (PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	for (i = 0; i < cdvdman_config_numblocks; i++, buffer = (const char *)buffer + CONFIG_BYTES) {
		if (!write_config_process(buffer, stat)) {
			VERBOSE_KPRINTF(1, ("WriteConfig fail Command busy\n"));
			break;
		}
		if (*stat) {
			VERBOSE_KPRINTF(1, ("WriteConfig fail status: 0x%02x\n", *stat));
			break;
		}
	}
	vSetEventFlag(cdvdman_scmd_event_id, 1);
	return i;
}
