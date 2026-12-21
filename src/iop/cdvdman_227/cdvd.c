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

/* Reads that check the sector ID before copying the payload. */
#define CHECK_DVD           1
#define CHECK_UNUSED        2       /* no read sets this state */
#define CHECK_CD            3
#define CHUNK_SECTORS       16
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
#define SCMD_TRIES          1       /* the tries of an S-command whose reply has the wrong size */

int cdvdman_clk_flg = 0;            /* the clock could be read at the start */
int cdvdman_cd36key = 0;
int cdvdman_ee_rpc_fno = 0;         /* the RPC function of cdvdfsv running, 0 if none */
int cdvdman_mmode = 0;              /* the media sceCdMmode() allows */

/* the version of the mechanism controller is at least ... */
int cdvdman_minver_10700 = 0;
int cdvdman_minver_20200 = 0;
int cdvdman_minver_20800 = 0;

u_char *cdvdman_toc_ptr;
int cdvdman_scmd_event_id;
int cdvdman_sfile_event_id;
int cdvdman_ncmd_efid;
int cdvdman_file_lock;
int cdvdman_interrupts_efid;
int cdvdman_gap1;                 /* unused, but part of the layout */
int cdvdman_gap2;                 /* unused, but part of the layout */
void (*cdvdman_command_cb)(int);
void *cdvdman_poff_data;
void (*cdvdman_cdstm0_cb)(int);
sceCdCLOCK cdvdman_startup_clock;
void (*cdvdman_poweroff_func)(void *);
void (*cdvdman_cdstm1_cb)(int);
volatile int cdvdman_current_command;       /* the function of the command running, SCECdFunc* */

volatile cdvdman_internal cdvdman_istruct;

static int raw_sector_bytes;
static int cdvdman_readptr;          /* the sectors of the read in progress that have arrived */
static SysClock cdvdman_read_timeout;
static SysClock cdvdman_ncmd_timeout;
static void *cdvdman_readbuf;
static int cdvdman_config_numblocks; /* the blocks of the configuration area opened */

static void cdvdman_write_scmd(cdvdman_internal *s);
static void Read2intrCDVD(int checked_read);
static int cdvdman_isdvd(void);
static int sceCdRead0_Rty(u_int lsn, u_int nsec, void *buf, sceCdRMode *mode, int ncmd);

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
	VERBOSE_KPRINTF(1, ("Mecacon %02x %02x %02x %02x\n", m_version[0], m_version[1], m_version[2], m_version[3]));
	if (mvored >= 0x10700)
		cdvdman_minver_10700 = 1;
	else
		cdvdman_minver_10700 = 0;
	if (mvored >= 0x20200)
		cdvdman_minver_20200 = 1;
	else
		cdvdman_minver_20200 = 0;
	if (mvored >= 0x20800)
		cdvdman_minver_20800 = 1;
	else
		cdvdman_minver_20800 = 0;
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

static int set_completion_event(int event, u_int bits)
{
	int state;

	if (sceCdSync(CD_SYNC_CHECK))
		return 0;
	CpuSuspendIntr(&state);
	cdvdman_istruct.completion_event = event;
	cdvdman_istruct.completion_bits = bits;
	CpuResumeIntr(state);
	return 1;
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

/* the interrupt of the drive */
static int intrh_cdrom(void *userdata)
{
	cdvdman_internal *s = userdata;
	volatile cdvdman_internal *drive = userdata;
	void (*callback)(int);
	volatile int dummy;             /* unused, but part of the layout */
	volatile u_char other = 0;      /* unused, but part of the layout */
	sceCdRMode cdrmode;
	int retry_speed;

	s->last_error = CDVDreg_ERROR;
	if (CDVDreg_PWOFF & CDVD_INTR_NCMD) {
		if (CDVDreg_READY & CDVD_READY_ERROR) {
			drive->wait_flag = -1;
			drive->wait_flag = -1; /* redundant as written */
		} else {
			drive->wait_flag = 1;
			drive->wait_flag = 1; /* redundant as written */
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
		drive->wait_flag = 1;
		drive->wait_flag = 1; /* redundant as written */
		s->ncmd_intr_count++;
		drive->ncmd_intr_count++;
		other = 1;
		CDVDreg_PWOFF = CDVD_INTR_OTHER;
	}
	iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE);
	if (s->last_error == SCECdErEOM && !s->dvd_flag)
		s->last_error = SCECdErNO;
	VERBOSE_KPRINTF(1, ("Intr call func_num: %d\n", cdvdman_current_command));
	dummy = s->stream_flag;
	if (!s->scmd_flag)
		cdvdman_write_scmd(s);
	if ((s->last_error == SCECdErREAD || (s->last_error == SCECdErABRT && s->last_read_timeout))
	    && !cdvdman_minver_20200 && !s->stream_flag && cdvdman_current_command == SCECdFuncRead && !s->dvd_flag
	    && !s->recover_status && s->read_mode.trycount != 1) {
		VERBOSE_KPRINTF(1, ("dec mode 0x00\n"));
		s->retry_reads = RECOVERY_SECTORS / s->read_sectors;
		if (!s->retry_reads)
			s->retry_reads = 1;
		else if (RECOVERY_SECTORS % s->read_sectors)
			s->retry_reads++;
		s->recovery_lsn = (s->read_lsn >= RECOVERY_MIN_LSN) ? s->read_lsn - RECOVERY_BACK
		                                                    : s->read_lsn + s->read_sectors + RECOVERY_AHEAD;
		s->read_mode.spindlctrl = CD_RETRY_SPIN;
		if (!sceCdRead0_Rty(s->recovery_lsn, s->read_sectors, s->read_buf, &s->read_mode, (u_char)s->command)) {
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
	retry_speed = CDVDreg_RETRYSPD & CDVD_RETRY_SPEED;
	if (retry_speed && (s->last_error == SCECdErREAD || (s->last_error == SCECdErABRT && s->last_read_timeout))
	    && !s->recover_status && !s->stream_flag && cdvdman_current_command != CD_FUNC_READ_ALT
	    && cdvdman_current_command != SCECdFuncReadCDDA && (u_int)(s->read_mode.trycount - 1) >= 4) {
		VERBOSE_KPRINTF(1, ("dec mode 0x01\n"));
		cdrmode.trycount = s->read_mode.trycount;
		cdrmode.datapattern = s->read_mode.datapattern;
		cdrmode.spindlctrl = retry_speed + CD_RETRY_BASE;
		if (sceCdRead0_Rty(s->read_lsn, s->read_sectors, s->read_buf, &cdrmode, (u_char)s->command)) {
			s->last_error = SCECdErNO;
			return 1;
		}
		s->last_error = SCECdErREAD;
	}
	cdvdman_istruct.last_read_timeout = 0;
	switch (s->recover_status) {
	case RECOVERY_ADVANCE:
		if (s->last_error != SCECdErNO
		    || !sceCdRead0_Rty(s->recovery_lsn, s->read_sectors, s->read_buf, &s->read_mode,
		        (u_char)s->command)) {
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
		if (!sceCdRead0(s->read_lsn, s->read_sectors, s->read_buf, &s->read_mode)) {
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
	if (s->stream_flag == CD_STREAM_IOP) {
		if (cdvdman_cdstm0_cb)
			cdvdman_cdstm0_cb(1);
		else
			VERBOSE_KPRINTF(1, ("Intr func0 no seting"));
	}
	if (s->stream_flag == CD_STREAM_EE) {
		if (cdvdman_cdstm1_cb)
			cdvdman_cdstm1_cb(1);
		else
			VERBOSE_KPRINTF(1, ("Intr func1 no seting"));
	}
	if (s->checked_read == CHECK_DVD || s->checked_read == CHECK_CD) {
		VERBOSE_KPRINTF(1, ("call Read2intrCDVD()\n"));
		Read2intrCDVD(s->checked_read);
	}
	if (!s->checked_read)
		cdvdman_readptr = 0;
	if (s->completion_event && cdvdman_current_command && !s->checked_read)
		iSetEventFlag(s->completion_event, s->completion_bits);
	VERBOSE_KPRINTF(1,
	    ("Intr call user callback func_addr %08x num %d flg %d\n", cdvdman_command_cb, cdvdman_current_command,
	        s->checked_read));
	callback = cdvdman_command_cb;
	if (!callback)
		goto clear_command;
	if (cdvdman_current_command && !s->checked_read) {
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
done:
	return 1;
}

static u_char cdvdman_ncmd = CDVD_NCMD_READ;   /* the last N-command sent */
static int cdvdman_chmedia = 0;
static int cdvdman_chflags[MEDIA_CLIENTS] = { 1, 1, 1 };
static int retry_step = 0;
static int cdvdman_retries = 0;

/* the system control of the library, for cdvdfsv, cdvdstm and the cdrom device */
int sceCdSC(int code, int *param)
{
	bootmode_t *bootmode;

	if (code == CD_SC_READ_TIMEOUT) {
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
		cdvdman_ee_rpc_fno = *param;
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

static void cdvdman_29c0(void)
{}

void cdvdman_init(void)
{
	u_int i;
	int scres;
	cdvdman_command_cb = 0;
	cdvdman_poweroff_func = 0;
	cdvdman_current_command = 0;
	RegisterIntrHandler(INUM_CDROM, HTYPE_C, intrh_cdrom, (void *)&cdvdman_istruct);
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
	u_char ready;
	u_char last;
	u_long flags;

	VERBOSE_PRINTF(1, ("sceCdInit called mode= %d\n", mode));
	switch (mode) {
	case SCECdEXIT:
		sceCdSync(CD_SYNC_WAIT);
		VERBOSE_PRINTF(1, ("Cdvdman Exit\n"));
		ReleaseIntrHandler(INUM_CDROM);
		break;
	case SCECdINIT:
	case SCECdINoD:
	default:
		VERBOSE_PRINTF(1, ("Cdvdman Init\n"));
		cdvdman_istruct.checked_read = 0;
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
		flags = INTR_EF_NCMD_DONE;
	} else {
		RESET_COMMAND_FLAGS();
		RESET_READ_STATUS(timeout);
		flags = INTR_EF_NCMD_DONE;
	}

	*timeout = 0;
	cdvdman_spinctl = -1;
	SetEventFlag(cdvdman_interrupts_efid, flags);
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

int sceCdBreak(void)
{
	u_long efbits;

	if (PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	VERBOSE_KPRINTF(1,
	    ("Break call: read2_flg= %d func= %d lsn= %d csec= %d nsec= %d\n", cdvdman_istruct.checked_read,
	        cdvdman_current_command, cdvdman_istruct.lsn, cdvdman_istruct.sectors_done,
	        cdvdman_istruct.total_sectors));
	cdvdman_istruct.command = 0;
	cdvdman_istruct.last_error = SCECdErABRT;
	cdvdman_istruct.thread_id = GetThreadId();
	cdvdman_istruct.checked_read = 0;
	cdvdman_istruct.recover_status = RECOVERY_IDLE;
	if (QueryIntrContext()) {
		iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE);
		iCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
	} else {
		SetEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE);
		CancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
	}
	if (!cdvdman_istruct.wait_flag) {
		if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY) {
			VERBOSE_KPRINTF(1, ("cdvd: NonInter END\n"));
			cdvdman_istruct.wait_flag = 1;
		}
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

/* Sets up the DMA transfer of the data of the next N-command. */
static void cdvdman_setdma3(u_char howto, u_short blkwords, u_short blkcount, void *maddress)
{
	volatile u_int dummy = 0;

	if (dmac_ch_get_chcr(IOP_DMAC_CDVD) & DMAC_CHCR_TR)
		CDVDreg_ABORT = 1;
	dmac_ch_set_chcr(IOP_DMAC_CDVD, 0);
	dummy = dmac_ch_get_chcr(IOP_DMAC_CDVD);
	CDVDreg_HOWTO = howto;
	dmac_ch_set_madr(IOP_DMAC_CDVD, (u_int)maddress);
	dmac_ch_set_bcr(IOP_DMAC_CDVD, (blkcount << 16) | blkwords);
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
	if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY
	    || (cdvdman_istruct.checked_read == CHECK_DVD && ncmd != CDVD_NCMD_READDVD)
	    || (cdvdman_istruct.checked_read == CHECK_UNUSED && ncmd != CDVD_NCMD_READ)) { /* redundant as written */
		if (check_cb == 1)
			vSetEventFlag(cdvdman_ncmd_efid, 1);
		return -1;
	}
	cdvdman_iocache = 0;
	if (dma3_param)
		cdvdman_setdma3(dma3_param->howto, dma3_param->blkwords, dma3_param->blkcount, dma3_param->maddress);
	cdvdman_current_command = func;
	disktype = CDVDreg_TYPE;
	if (!cdvdman_minver_10700 && cdvdman_ncmd == CDVD_NCMD_READ && ncmd != CDVD_NCMD_NOP && ncmd != cdvdman_ncmd
	    && ncmd != CDVD_NCMD_READCDDA && ncmd != CDVD_NCMD_READFULL && ncmd != CDVD_NCMD_READDVD
	    && ((disktype != SCECdPS2DVD && disktype != SCECdDVDV && disktype != SCECdCDDA)
	        || ncmd == CDVD_NCMD_STOP)) {
		cdvdman_ncmd_timeout.hi = 0;
		cdvdman_ncmd_timeout.low = MSEC_TO_SYSCLOCK(3000);
		vSetAlarm(&cdvdman_ncmd_timeout, ncmd_timeout_alarm_cb, &cdvdman_ncmd_timeout);
		while (CDVDreg_STATUS != SCECdStatPause) {
			VERBOSE_KPRINTF(1, ("device status 0x%02x\n", CDVDreg_STATUS));
			if (!cdvdman_ncmd_timeout.low) {
				cdvdman_ncmd = ncmd;
				if (check_cb == 1)
					vSetEventFlag(cdvdman_ncmd_efid, 1);
				return -1;
			}
			vDelayThread(1000);
		}
		vCancelAlarm(ncmd_timeout_alarm_cb, &cdvdman_ncmd_timeout);
	}
	cdvdman_ncmd = ncmd;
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
		if (cdvdman_chflags[code])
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
		VERBOSE_KPRINTF(1, ("sceCdGetError: %d\n", cdvdman_istruct.last_error));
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
		dma3_param.maddress = cdvdman_toc_ptr;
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
		break;
	case SCECdPS2DVD:
	case SCECdDVDV:
		dma3_param.howto = CDVD_DMA_MODE(4);
		dma3_param.blkwords = 4;
		dma3_param.blkcount = DMA_BLOCKS(DVD_TOC_BYTES, 4);
		dma3_param.maddress = toc;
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
	case SCECdDVDV:
		return 1;
	default:
		return 0;
	}
}

static int sceCdRead0_Rty(u_int lsn, u_int nsec, void *buf, sceCdRMode *mode, int ncmd)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];

	cdvdman_readbuf = buf;
	*(u_int *)&ndata[0] = lsn;
	*(u_int *)&ndata[4] = nsec;
	ndata[8] = mode->trycount;
	ndata[9] = cdvdman_speedctl(mode->spindlctrl, cdvdman_isdvd());
	dma3_param.maddress = buf;
	if (ncmd == CDVD_NCMD_READ) {
		ndata[10] = mode->datapattern;
		switch (mode->datapattern) {
		case SCECdSecS2328:
			dma3_param.blkwords = 6;
			dma3_param.blkcount = nsec * DMA_BLOCKS(CD_SUBHEADER_BYTES, 6);
			dma3_param.howto = CDVD_DMA_MODE(6);
			break;
		case SCECdSecS2340:
			dma3_param.blkwords = 15;
			dma3_param.blkcount = nsec * DMA_BLOCKS(CD_RAW_BYTES, 15);
			dma3_param.howto = CDVD_DMA_MODE(15);
			break;
		case SCECdSecS2048:
		default:
			dma3_param.blkwords = 32;
			dma3_param.blkcount = nsec * DMA_BLOCKS(CD_SECTOR_BYTES, 32);
			dma3_param.howto = CDVD_DMA_MODE(32);
			break;
		}
		if (cdvdman_send_ncmd(CDVD_NCMD_READ, ndata, sizeof(ndata), SCECdFuncRead, &dma3_param, 0) < 0)
			return 0;
	} else if (ncmd == CDVD_NCMD_READDVD) {
		dma3_param.howto = CDVD_DMA_MODE(12);
		dma3_param.blkwords = 12;
		dma3_param.blkcount = nsec * DMA_BLOCKS(DVD_RAW_BYTES, 12);
		ndata[10] = 0;
		if (cdvdman_send_ncmd(CDVD_NCMD_READDVD, ndata, sizeof(ndata), SCECdFuncReadDVD, &dma3_param, 0) < 0)
			return 0;
	} else
		return 0;
	return 1;
}

int sceCdRead0(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];
	u_long efbits;
	int dvd;

	if (PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	VERBOSE_KPRINTF(1,
	    ("DVD/CD read: sceCdRead0 sec %d num %d spin %d trycnt %d  addr %08x\n", lsn, sectors, mode->spindlctrl,
	        mode->trycount, buf));
	cdvdman_readbuf = buf;
	switch (mode->datapattern) {
	case SCECdSecS2328:
		dma3_param.blkwords = 6;
		dma3_param.blkcount = sectors * DMA_BLOCKS(CD_SUBHEADER_BYTES, 6);
		dma3_param.howto = CDVD_DMA_MODE(6);
		break;
	case SCECdSecS2340:
		dma3_param.blkwords = 15;
		dma3_param.blkcount = sectors * DMA_BLOCKS(CD_RAW_BYTES, 15);
		dma3_param.howto = CDVD_DMA_MODE(15);
		break;
	case SCECdSecS2048:
	default:
		dma3_param.blkwords = 32;
		dma3_param.blkcount = sectors * DMA_BLOCKS(CD_SECTOR_BYTES, 32);
		dma3_param.howto = CDVD_DMA_MODE(32);
		break;
	}
	cdvdman_istruct.dvd_flag = dvd = cdvdman_isdvd();
	memcpy((void *)&cdvdman_istruct.read_mode, mode, sizeof(sceCdRMode));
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

int sceCdRead(u_int lbn, u_int sectors, void *buf, sceCdRMode *mode)
{
	int ret;
	int dvd;
	u_int chunk_sectors;
	int unused;

	dvd = cdvdman_isdvd();
	if (!dvd) {
		if (mode->datapattern == SCECdSecS2328)
			return sceCdRead0(lbn, sectors, buf, mode);
	}
	if (cdvdman_cd36key) {
		if (mode->spindlctrl == SCECdSpinNom)
			mode->spindlctrl = SCECdSpinStm;
		return sceCdRead0(lbn, sectors, buf, mode);
	}
	if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY || cdvdman_istruct.checked_read) {
		VERBOSE_KPRINTF(1,
		    ("sceCdRead: Double Booking error r2f= %d waf= %d\n", cdvdman_istruct.checked_read,
		        cdvdman_istruct.wait_flag));
		return 0;
	}
	cdvdman_readbuf = buf;
	cdvdman_readptr = 0;
	cdvdman_istruct.lsn = lbn;
	cdvdman_istruct.sectors_done = 0;
	cdvdman_istruct.total_sectors = sectors;
	cdvdman_istruct.destination = (int)buf;
	cdvdman_istruct.pattern = SCECdSecS2048;
	cdvdman_istruct.cdrmode.trycount = mode->trycount;
	cdvdman_istruct.cdrmode.spindlctrl = mode->spindlctrl;
	chunk_sectors = sectors <= CHUNK_SECTORS ? sectors : CHUNK_SECTORS - (lbn & (CHUNK_SECTORS - 1));
	if (!sectors)
		chunk_sectors = 0;
	cdvdman_istruct.chunk_sectors = chunk_sectors;
	cdvdman_read_timeout.hi = 0;
	cdvdman_read_timeout.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	vSetAlarm(&cdvdman_read_timeout, read_timeout_alarm_cb, &cdvdman_read_timeout);
	if (!dvd) {
		cdvdman_istruct.cdrmode.datapattern = SCECdSecS2340;
		cdvdman_istruct.pattern = mode->datapattern;
		cdvdman_istruct.checked_read = CHECK_CD;
		ret = sceCdRead0(lbn, chunk_sectors, cdvdman_toc_ptr, (sceCdRMode *)&cdvdman_istruct.cdrmode);
		if (!ret) {
			cdvdman_istruct.last_error = SCECdErREADCFR;
			cdvdman_istruct.chunk_sectors = 0;
			cdvdman_istruct.checked_read = 0;
			vCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
			return 0;
		}
	} else {
		cdvdman_istruct.cdrmode.datapattern = SCECdSecS2048;
		cdvdman_istruct.checked_read = CHECK_DVD;
		ret = sceCdRV(lbn, chunk_sectors, cdvdman_toc_ptr, mode);
		if (!ret) {
			cdvdman_istruct.last_error = SCECdErREADCFR;
			cdvdman_istruct.chunk_sectors = 0;
			cdvdman_istruct.checked_read = 0;
			vCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
			return 0;
		}
	}
	return 1;
}

/* Check the CD timecode or DVD physical sector number in each raw sector.
   If an ID differs, approach the requested chunk again in steps of 16 sectors. */
static void Read2intrCDVD(int checked_read)
{
	u_int size;
	int ret;
	int unused;
	sceCdRMode *mode;
	u_int sector_lsn = 0;
	int layer = 0;
	u_int count;
	sceCdlLOCCD pos;

	iCancelAlarm(read_timeout_alarm_cb, &cdvdman_read_timeout);
	if (cdvdman_istruct.last_error != SCECdErNO) {
		cdvdman_retries = 0;
		retry_step = 0;
		cdvdman_readptr = 0;
		cdvdman_istruct.checked_read = 0;
		return;
	}
	for (count = 0; count < cdvdman_istruct.chunk_sectors; count++) {
		if (checked_read == CHECK_CD) {
			pos.minute = cdvdman_toc_ptr[count * CD_RAW_BYTES];
			pos.second = cdvdman_toc_ptr[count * CD_RAW_BYTES + 1];
			pos.sector = cdvdman_toc_ptr[count * CD_RAW_BYTES + 2];
			sector_lsn = sceCdPosToInt(&pos);
		} else {
			sector_lsn = cdvdman_toc_ptr[count * DVD_RAW_BYTES + 3];
			sector_lsn += cdvdman_toc_ptr[count * DVD_RAW_BYTES + 2] << 8;
			sector_lsn += cdvdman_toc_ptr[count * DVD_RAW_BYTES + 1] << 16;
			layer = cdvdman_toc_ptr[count * DVD_RAW_BYTES] & 1;
			sector_lsn -= DVD_PSN_BASE;
		}
		if (sector_lsn != cdvdman_istruct.lsn + cdvdman_istruct.sectors_done + count)
			break;
	}
	if (cdvdman_retries >= MAX_RETRIES) {
		cdvdman_istruct.last_error = SCECdErREADCF;
		cdvdman_retries = 0;
		retry_step = 0;
		cdvdman_readptr = 0;
		cdvdman_istruct.checked_read = 0;
		return;
	}
	mode = (sceCdRMode *)&cdvdman_istruct.cdrmode;
	if (checked_read == CHECK_CD) {
		raw_sector_bytes = CD_RAW_BYTES;
	} else {
		if (layer)
			mode->spindlctrl = SCECdSpinStm;
		raw_sector_bytes = DVD_RAW_BYTES;
	}
	if (count != cdvdman_istruct.chunk_sectors || (layer && checked_read == CHECK_DVD)) {
		if (!retry_step) {
			cdvdman_retries++;
			VERBOSE_KPRINTF(1,
			    ("Read_IOP Sector_ID error lsn= %d readlsn= %d\n",
			        cdvdman_istruct.lsn + cdvdman_istruct.sectors_done + count, sector_lsn));
			retry_step = RETRY_STEPS;
		}
		if (cdvdman_istruct.lsn + cdvdman_istruct.sectors_done < RETRY_STEPS * CHUNK_SECTORS) {
			if (checked_read == CHECK_CD)
				ret = sceCdRead0(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done
				        + CHUNK_SECTORS * (retry_step - 1),
				    cdvdman_istruct.chunk_sectors, cdvdman_toc_ptr, mode);
			else
				ret = sceCdRV(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done
				        + CHUNK_SECTORS * (retry_step - 1),
				    cdvdman_istruct.chunk_sectors, cdvdman_toc_ptr, mode);
		} else {
			if (checked_read == CHECK_CD)
				ret = sceCdRead0(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done
				        - CHUNK_SECTORS * (retry_step - 1),
				    cdvdman_istruct.chunk_sectors, cdvdman_toc_ptr, mode);
			else
				ret = sceCdRV(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done
				        - CHUNK_SECTORS * (retry_step - 1),
				    cdvdman_istruct.chunk_sectors, cdvdman_toc_ptr, mode);
		}
		if (!ret) {
			VERBOSE_KPRINTF(1, ("Retry Read Fatal Error\n"));
			cdvdman_istruct.last_error = SCECdErNORDY;
			cdvdman_retries = 0;
			retry_step = 0;
			cdvdman_readptr = 0;
			cdvdman_istruct.checked_read = 0;
		} else {
			cdvdman_read_timeout.hi = 0;
			cdvdman_read_timeout.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
			iSetAlarm(&cdvdman_read_timeout, read_timeout_alarm_cb, &cdvdman_read_timeout);
		}
		if (retry_step)
			retry_step--;
	} else {
		cdvdman_retries = 0;
		if (cdvdman_istruct.pattern != SCECdSecS2340) {
			size = cdvdman_istruct.pattern == SCECdSecS2048 ? CD_SECTOR_BYTES : CD_SUBHEADER_BYTES;
			for (count = 0; count < cdvdman_istruct.chunk_sectors; count++) {
				optimized_memcpy((void *)cdvdman_istruct.destination,
				    cdvdman_toc_ptr + CD_HEADER_BYTES + count * raw_sector_bytes, size);
				cdvdman_istruct.destination += size;
			}
		} else {
			count = CD_RAW_BYTES * cdvdman_istruct.chunk_sectors;
			optimized_memcpy((void *)cdvdman_istruct.destination, cdvdman_toc_ptr, count);
			cdvdman_istruct.destination += count;
		}
		cdvdman_readptr = cdvdman_istruct.sectors_done;
		cdvdman_istruct.sectors_done += cdvdman_istruct.chunk_sectors;
		if (cdvdman_istruct.sectors_done >= cdvdman_istruct.total_sectors) {
			cdvdman_readptr = 0;
			cdvdman_istruct.checked_read = 0;
			return;
		}
		cdvdman_istruct.chunk_sectors =
		    cdvdman_istruct.sectors_done + CHUNK_SECTORS < cdvdman_istruct.total_sectors
		    ? CHUNK_SECTORS
		    : cdvdman_istruct.total_sectors - cdvdman_istruct.sectors_done;
		if (checked_read == CHECK_CD)
			ret = sceCdRead0(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done,
			    cdvdman_istruct.chunk_sectors, cdvdman_toc_ptr, mode);
		else
			ret = sceCdRV(cdvdman_istruct.lsn + cdvdman_istruct.sectors_done, cdvdman_istruct.chunk_sectors,
			    cdvdman_toc_ptr, mode);
		if (!ret) {
			cdvdman_istruct.last_error = SCECdErNORDY;
			cdvdman_readptr = 0;
			cdvdman_istruct.checked_read = 0;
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

int sceCdRV(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode)
{
	cdvd_dma3_param dma3_param;
	char ndata[READ_PARAM_BYTES];
	u_long efbits;
	int dvd;

	if (CDVDreg_TYPE != SCECdPS2DVD
	    || PollEventFlag(cdvdman_ncmd_efid, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	VERBOSE_KPRINTF(1,
	    ("RV read: sec %d num %d spin %d trycnt %d  addr %08x\n", lsn, sectors, mode->spindlctrl, mode->trycount,
	        buf));
	cdvdman_readbuf = buf;
	cdvdman_istruct.dvd_flag = dvd = cdvdman_isdvd();
	memcpy((void *)&cdvdman_istruct.read_mode, mode, sizeof(sceCdRMode));
	*(u_int *)&ndata[0] = cdvdman_istruct.read_lsn = lsn;
	*(u_int *)&ndata[4] = cdvdman_istruct.read_sectors = sectors;
	ndata[8] = mode->trycount;
	ndata[9] = cdvdman_speedctl(mode->spindlctrl, dvd);
	ndata[10] = 0;
	dma3_param.howto = CDVD_DMA_MODE(12);
	dma3_param.blkwords = 12;
	dma3_param.blkcount = sectors * DMA_BLOCKS(DVD_RAW_BYTES, 12);
	dma3_param.maddress = cdvdman_istruct.read_buf = buf;
	if (cdvdman_send_ncmd(CDVD_NCMD_READDVD, ndata, sizeof(ndata), SCECdFuncReadDVD, &dma3_param, 0) < 0) {
		vSetEventFlag(cdvdman_ncmd_efid, 1);
		return 0;
	}
	vSetEventFlag(cdvdman_ncmd_efid, 1);
	return 1;
}

int sceCdSeek(u_int lbn)
{
	return cdvdman_send_ncmd(CDVD_NCMD_SEEK, &lbn, sizeof(lbn), SCECdFuncSeek, NULL, 1) >= 0;
}

int sceCdRI(u_char *buffer, u_int *stat)
{
	char rdata[SCMD_REPLY_SIZE];
	int ret;

	ret = set_prev_command(CDVD_SCMD_READILINKID, NULL, 0, rdata, 9, 1);
	*stat = (u_char)rdata[0];
	memcpy(buffer, rdata + 1, 8);
	return ret;
}

int sceCdRM(char *buffer, u_int *stat)
{
	u_char reply[SCMD_REPLY_SIZE];
	char offset[8];
	u_long efbits;
	int first, second;
	u_int version;

	*stat = 0;
	first = sceCdMV(reply, stat);
	version = reply[3];
	version |= reply[2] << 8;
	version |= reply[1] << 16;
	if (first != 1 || version < 0x10500) {
		memcpy(buffer, "M_NAME_UNKNOWN\0", 16);
		*stat |= 0x40;
		return 1;
	}
	if (PollEventFlag(cdvdman_scmd_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	DelayThread(SCMD_POLL_US);
	offset[0] = 0;
	first = set_prev_command(CDVD_SCMD_READMODEL, offset, 1, (char *)reply, 9, 0);
	*stat = reply[0];
	memcpy(buffer, reply + 1, 8);
	DelayThread(SCMD_POLL_US);
	offset[0] = 8;
	second = set_prev_command(CDVD_SCMD_READMODEL, offset, 1, (char *)reply, 9, 0);
	*stat |= reply[0];
	memcpy(buffer + 8, reply + 1, 8);
	vSetEventFlag(cdvdman_scmd_event_id, 1);
	return first && second;
}

/* Reads the 8 bytes of the ID of the console into buffer, the status of the drive in *stat. */
int sceCdReadConsoleID(u_char *buffer, u_int *stat)
{
	char rdata[SCMD_REPLY_SIZE];
	char wdata[1];
	int ret;

	wdata[0] = CDVD_SUBCMD_CONSOLEID;
	ret = set_prev_command(CDVD_SCMD_SUBCMD, wdata, 1, rdata, 9, 1);
	*stat = (u_char)rdata[0];
	memcpy(buffer, rdata + 1, 8);
	return ret;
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

int sceCdMmode(int media)
{
	cdvdman_mmode = media;
	return 1;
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
	ret = set_prev_command(CDVD_SCMD_READCONFIG, NULL, 0, (char *)rdata, SCMD_REPLY_SIZE, 1);
	*stat = (u_char)(rdata[0] + rdata[1] + rdata[2] + rdata[3] + rdata[4] + rdata[5] + rdata[6] + rdata[7]
	            + rdata[8] + rdata[9] + rdata[10] + rdata[11] + rdata[12] + rdata[13] + rdata[14])
	    != rdata[CONFIG_BYTES]; /* NOTE: bug: timeout leaves rdata unset. */
	memcpy(buffer, rdata, CONFIG_BYTES);
	return ret;
}

int sceCdReadConfig(void *buffer, u_int *stat)
{
	int i;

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
	return set_prev_command(CDVD_SCMD_WRITECONFIG, (char *)wdata, SCMD_PARAM_SIZE, (char *)stat, 1, 1);
}

int sceCdWriteConfig(const void *buffer, u_int *stat)
{
	int i;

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
	return i;
}
