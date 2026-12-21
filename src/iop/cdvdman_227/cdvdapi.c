/*
 * CDVDMAN: waiting for the commands of the drive, the state of the disc and
 * the drive, the IDs of the console, and the stream of sectors to the IOP,
 * which the drive interrupt fills one bank at a time.
 */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <ioman.h>
#include <kerror.h>
#include "cdvdman.h"
#include <cdvdreg.h>
#include <cdvdstream.h>

extern cdvdman_internal cdvdman_istruct;

int cdvdman_sync_timeout = 15000;   /* in milliseconds, for CD_SYNC_TIMEOUT and CD_SYNC_TIMEOUT2 */
int cdvdman_stream_timeout = 5000;

#define SFNAME_MAX          1024

static u_int target_lsn;
static char cdvdman_sfname[SFNAME_MAX];     /* the name sceCdSearchFile() looks for */

static u_int sync_timeout_alarm_cb(void *userdata)
{
	SysClock *clock = userdata;

	Kprintf("Cdvd Time Out %d(msec)\n", clock->low / IOP_TICKS_PER_MS);
	return !sceCdBreak();
}

int sceCdSetTimeout(int param, int timeout)
{
	if (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
		return 0;
	switch (param) {
	case CD_TIMEOUT_SYNC:
		cdvdman_sync_timeout = timeout;
		return 1;
	case CD_TIMEOUT_STREAM:
		cdvdman_stream_timeout = timeout;
		return 1;
	default:
		return 0;
	}
}

int sceCdSync(int mode)
{
	SysClock clock;
	u_long efbits;

	VERBOSE_KPRINTF(1, ("sceCdSync: Call mode %d Com %x\n", mode, (u_char)cdvdman_istruct.command));
	switch (mode) {
	case CD_SYNC_WAIT:
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		break;
	case CD_SYNC_CHECK:
		return !sceCdCheckCmd() || cdvdman_istruct.checked_read;
	case CD_SYNC_TIMEOUT:
		clock.hi = 0;
		clock.low = MSEC_TO_SYSCLOCK(cdvdman_sync_timeout);
		vSetAlarm(&clock, sync_timeout_alarm_cb, &clock);
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		vCancelAlarm(sync_timeout_alarm_cb, &clock);
		break;
	case CD_SYNC_TIMEOUT_LONG:
		clock.hi = 0;
		clock.low = MSEC_TO_SYSCLOCK(30000);
		vSetAlarm(&clock, sync_timeout_alarm_cb, &clock);
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		vCancelAlarm(sync_timeout_alarm_cb, &clock);
		break;
	case CD_SYNC_NCMD:
		while (!sceCdCheckCmd())
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		break;
	case CD_SYNC_TIMEOUT2:
		clock.hi = 0;
		clock.low = MSEC_TO_SYSCLOCK(cdvdman_sync_timeout);
		vSetAlarm(&clock, sync_timeout_alarm_cb, &clock);
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		vCancelAlarm(sync_timeout_alarm_cb, &clock);
		break;
	case CD_SYNC_ALL:
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read || cdvdman_ee_rpc_fno
		    || cdvdman_istruct.stream_flag) {
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
			if (cdvdman_ee_rpc_fno)
				DelayThread(8000);
		}
		break;
	case CD_SYNC_ALL_CHECK:
		return !sceCdCheckCmd() || cdvdman_istruct.checked_read || cdvdman_ee_rpc_fno
		    || cdvdman_istruct.stream_flag;
	default:
		while (!sceCdCheckCmd() || cdvdman_istruct.checked_read)
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		break;
	}
	VERBOSE_KPRINTF(1,
	    ("sceCdSync: Command= %d Error= %d\n", (u_char)cdvdman_istruct.command,
	        (u_char)cdvdman_istruct.last_error));
	return 0;
}

int sceCdSpinCtrlIOP(u_int speed)
{
	VERBOSE_KPRINTF(1, ("sceCdSpinCtrlIOP speed= %d\n", speed));
	cdvdman_spinctl = speed;
	return 1;
}

int sceCdSearchFile(sceCdlFILE *fp, const char *name)
{
	int i;
	int ret;
	u_long efbits;

	if (PollEventFlag(cdvdman_sfile_event_id, 1, WEF_AND | WEF_CLEAR, &efbits) == KE_EVF_COND)
		return 0;
	for (i = 0; i < SFNAME_MAX - 1 && name[i] != '\0'; i++)
		cdvdman_sfname[i] = name[i];
	cdvdman_sfname[i] = '\0';
	ret = CdSearchFileInner(fp, cdvdman_sfname);
	vSetEventFlag(cdvdman_sfile_event_id, 1);
	return ret;
}

int sceCdGetToc(u_char *toc)
{
	return cdvdman_gettoc(toc);
}

int sceCdDiskReady(int mode)
{
	u_long efbits;

	efbits = 0;
	VERBOSE_KPRINTF(1, ("DISK READY call from iop\n"));
	switch (mode) {
	case CD_READY_WAIT:
		VERBOSE_KPRINTF(1, ("Wait Drive Ready %x\n", CDVDreg_READY));
		while ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY
		    || cdvdman_istruct.checked_read) {
			vDelayThread(2000);
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &efbits);
		}
		break;
	case CD_READY_REGISTER:
		return CDVDreg_READY;
	default:
		if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY
		    && !cdvdman_istruct.checked_read)
			break;
		VERBOSE_KPRINTF(1, ("Drive Not Ready\n"));
		return SCECdNotReady;
	}
	return SCECdComplete;
}

int sceCdGetDiskType(void)
{
	return CDVDreg_TYPE;
}

static int disc_seen = 0;

int sceCdStatus(void)
{
	int disktype;
	int status;
	u_int result;
	u_char rdata;

	disktype = CDVDreg_TYPE;
	status = CDVDreg_STATUS;
	if (disktype == SCECdNODISC && !disc_seen) {
		if (cdvdman_scmd_sender_03_30(&rdata, &result) == 1 && !result) {
			/* without a disc the drive does not report the tray: ask the mechacon */
			status &= ~SCECdStatShellOpen;
			if (rdata & CDVD_TRAY_OPEN)
				status |= SCECdStatShellOpen;
		}
	} else {
		disc_seen = 1;
	}
	if (cdvdman_istruct.power_flag)
		status = -1;
	return status;
}

/* the BCD position of a sector on a CD, 150 sectors (2 seconds) after its number */
sceCdlLOCCD *sceCdIntToPos(int i, sceCdlLOCCD *p)
{
	int sec, min;

	i += CD_LEAD_IN;
	sec = i / CD_FRAMES_PER_SEC;
	min = sec / 60;
	p->sector = DEC2BCD(i - sec * CD_FRAMES_PER_SEC);
	p->second = DEC2BCD(sec - min * 60);
	p->minute = DEC2BCD(min);
	return p;
}

int sceCdPosToInt(sceCdlLOCCD *p)
{
	return (BCD2DEC(p->minute) * 60 + BCD2DEC(p->second)) * CD_FRAMES_PER_SEC + BCD2DEC(p->sector) - CD_LEAD_IN;
}

#define ID_ROM_BASE     ((const volatile u_char *)0xbfbf0000)
#define ID_ROM_SIZE     0x10000
#define ID_GUID_WORD    2
#define ID_MODEL_WORD   11
#define DEFAULT_MODEL   0x1a0002
#define GUID_PREFIX     0x08004600

enum {
	ID_GUID,
	ID_MODEL
};

/* The checksum covers the whole ROM. Only the first 128 bytes hold the ID fields. */
static int read_rom_id(int kind, u_int *id)
{
	u_int header[32];
	u_int word;
	const volatile u_char *src = ID_ROM_BASE;
	u_char *dst = (u_char *)header;
	u_char *byte;
	u_int sum = 0;
	u_int i, j;

	for (i = 0; i < sizeof(header) / sizeof(word); i++) {
		byte = (u_char *)&word;
		j = 0;
		do {
			j++;
			*byte++ = *dst++ = *src++;
		} while (j < sizeof(word));
		sum += word;
	}
	for (; i < ID_ROM_SIZE / sizeof(word); i++) {
		byte = (u_char *)&word;
		j = 0;
		do {
			j++;
			*byte++ = *src++;
		} while (j < sizeof(word));
		sum += word;
	}
	if (sum) {
		Kprintf("# checksum error %d\n", sum);
		return 0;
	}
	if (kind == ID_GUID) {
		id[0] = header[ID_GUID_WORD];
		id[1] = header[ID_GUID_WORD + 1];
	} else {
		*id = header[ID_MODEL_WORD];
	}
	return 1;
}

static int has_id_rom(void)
{
	bootmode_t *machine = QueryBootMode(BOOT_MODE_MACHINE);

	if (machine && (machine->value & 0xfffc) == MACHINE_T10K)
		return 1;
	return 0;
}

static int has_ilink_id(void)
{
	return QueryBootMode(BOOT_MODE_MACHINE) == NULL;
}

static SysClock startup_id = { 0, 0 };

static int read_id(int kind, u_int *id)
{
	u_int ilink[2];
	SysClock now;
	u_int status = -1;
	int ret;

	if (has_id_rom()) {
		ret = read_rom_id(kind, id);
		if (ret == 1 && kind == ID_MODEL && *id == (u_int)-1)
			*id = DEFAULT_MODEL;
		return ret;
	}
	if (has_ilink_id()) {
		if (!sceCdRI((u_char *)ilink, &status) || status)
			return 0;
	} else {
		if (!startup_id.low && !startup_id.hi) {
			GetSystemTime(&now);
			startup_id.low = now.low;
			startup_id.hi = now.hi;
		}
		ilink[0] = startup_id.low;
		ilink[1] = startup_id.hi;
	}
	if (kind == ID_GUID) {
		id[0] = GUID_PREFIX | *(u_char *)ilink;
		id[1] = ilink[1];
	} else {
		*id = ilink[0] >> 8;
	}
	return 1;
}

int sceCdReadGUID(u_int *guid)
{
	return read_id(ID_GUID, guid);
}

int sceCdReadModelID(u_int *id)
{
	return read_id(ID_MODEL, id);
}

/* The interrupt fills the stream one bank at a time. */
#define TRACE(args) VERBOSE_KPRINTF(1, args)
#define BANK_STATUS full[0], full[1], full[2], full[3], full[4], write_bank, read_bank
#define TRACE_OVERRUN() TRACE(("CD read buffer over run %d %d %d %d %d gp %d pp %d\n", BANK_STATUS))

static volatile u_int buffer_sectors = 0;   /* unused, but part of the layout */
static volatile u_int bank_bytes = 0;
static volatile u_int bank_count = 0;
static u_char *volatile buffer = NULL;
static volatile u_int bank_sectors = 0;
static int drive_error = 0;
static volatile int stream_error = 0;
static int retries = 0;
sceCdRMode cdvdman_default_read_mode;
static volatile u_char full[MAX_BANKS];
static volatile u_int next_lsn;
static volatile int write_bank;
static volatile int read_bank;
static volatile u_int read_offset;
static volatile sceCdRMode read_mode;
static volatile int starting;
static SysClock alarm_clock;
static u_int last_stream_error;

static u_int read_done(void *arg);

static int iop_stream(u_int lsn, u_int size, void *addr, int command, sceCdRMode *mode, u_int *error);
static int signal_reader(void)
{
	int ret;

	if (QueryIntrContext())
		ret = iSetEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE);
	else
		ret = SetEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE);
	return ret;
}

int sceCdStInit(u_int bufmax, u_int bankmax, void *buffer)
{
	TRACE(("sceCdStInit call\n"));
	signal_reader();
	return iop_stream(bufmax, bankmax, buffer, STM_INIT, &cdvdman_default_read_mode, &last_stream_error);
}

int sceCdStStart(u_int lbn, sceCdRMode *mode)
{
	TRACE(("sceCdStStart call\n"));
	return iop_stream(lbn, 0, NULL, STM_START, mode, &last_stream_error);
}

int sceCdStSeekF(u_int lsn)
{
	TRACE(("sceCdStSeekF call\n"));
	return iop_stream(lsn, 0, NULL, STM_SEEKF, NULL, &last_stream_error);
}

int sceCdStSeek(u_int lbn)
{
	TRACE(("sceCdStSeek call\n"));
	return iop_stream(lbn, 0, NULL, STM_SEEK, NULL, &last_stream_error);
}

int sceCdStStop(void)
{
	TRACE(("sceCdStStop call\n"));
	signal_reader();
	return iop_stream(0, 0, NULL, STM_STOP, NULL, &last_stream_error);
}

static int read_bytes(u_int size, u_char *dst, int blocking, u_int *error)
{
	int status;
	u_long bits;
	u_int last_error;
	int total, count;
	u_int saved_error;
	u_int requested = size;

	TRACE(("sceCdStRead call read size= %d mode= %d\n", size, blocking));
	if (!sceCdSC(CD_SC_GET_STREAM, &status))
		return 0;
	total = 0;
	saved_error = 0;
	if (blocking) {
		signal_reader();
		do {
			WaitEventFlag(cdvdman_interrupts_efid, INTR_EF_NCMD_DONE, WEF_AND, &bits);
			count = iop_stream(0, requested - total, dst + total, STM_FETCH, &cdvdman_default_read_mode,
			    &last_error);
			total += count;
			if (last_error)
				saved_error = last_error;
			TRACE(("sceCdStRead BLK Read cur_size= %d req_size= %d err 0x%x\n", total, requested,
			    last_error));
		} while (total != requested && (!last_error || count));
		*error = saved_error;
	} else {
		return iop_stream(0, size, dst, STM_FETCH, &cdvdman_default_read_mode, error);
	}
	return total;
}

int sceCdStRead(u_int sectors, u_int *buffer, u_int mode, u_int *error)
{
	return read_bytes(sectors * CD_SECTOR_BYTES, (u_char *)buffer, mode, error) / CD_SECTOR_BYTES;
}

int sceCdStPause(void)
{
	TRACE(("sceCdStPause call\n"));
	signal_reader();
	return iop_stream(0, 0, NULL, STM_PAUSE, &cdvdman_default_read_mode, &last_stream_error);
}

int sceCdStResume(void)
{
	TRACE(("sceCdStResume call\n"));
	signal_reader();
	return iop_stream(0, 0, NULL, STM_RESUME, &cdvdman_default_read_mode, &last_stream_error);
}

int sceCdStStat(void)
{
	TRACE(("sceCdStStat call\n"));
	return iop_stream(0, 0, NULL, STM_STAT, NULL, &last_stream_error);
}

static int iop_stream(u_int lsn, u_int size, void *addr, int command, sceCdRMode *mode, u_int *error)
{
	int state, result, previous, banks, started = 0;
	u_int i, remaining, length;
	u_char *dst;

	TRACE(("CD Stream Call mode= %d\n", command));
	*error = 0;
	if (starting == STREAM_SEEKING && command != STM_SEEKF && command != STM_STOP)
		return 0;
	if (command == STM_RESUME) {
		sceCdSC(CD_STREAM_IOP, &drive_error);
		if (!sceCdNop()) {
			sceCdSC(CD_STREAM_OFF, &drive_error);
			return 0;
		}
		return 1;
	}
	if (command == STM_PAUSE) {
		CpuSuspendIntr(&state);
		vCancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		sceCdSync(CD_SYNC_WAIT);
		vCancelAlarm(sync_timeout_alarm_cb, &alarm_clock);
		return 1;
	}
	if (command == STM_STAT) {
		int bank = read_bank;
		int producer = write_bank;

		if (!full[bank]) {
			previous = bank++;
			if (bank >= bank_count)
				bank = 0;
			if (!full[bank])
				bank = previous;
		}
		for (i = 0; i < bank_count; i++) {
			if (!full[bank] || producer == bank)
				break;
			if (++bank >= bank_count)
				bank = 0;
		}
		return i * (bank_bytes / CD_SECTOR_BYTES);
	}
	if (command == STM_INIT) {
		sceCdstm0Cb((void (*)(int))read_done);
		/* STM_INIT supplies the capacity in sectors and the number of banks. */
		buffer_sectors = lsn;
		bank_sectors = lsn / size;
		bank_bytes = bank_sectors * CD_SECTOR_BYTES;
		buffer = addr;
		bank_count = size;  /* NOTE: bug: no check against MAX_BANKS */
		Kprintf("Stream Buffer 1Bank %dbyte %dbanks addr:%08x %dbyte used.\n", bank_bytes, bank_count, buffer,
		    bank_bytes * bank_count);
		return 1;
	}
	if (command == STM_STOP) {
		CpuSuspendIntr(&state);
		starting = 0;
		vCancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		sceCdBreak();
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		drive_error = 0;
		sceCdSC(CD_SC_SET_ERROR, &drive_error);
		vCancelAlarm(sync_timeout_alarm_cb, &alarm_clock);
		return 1;
	}
	if (command == STM_START) {
		read_mode.datapattern = mode->datapattern;
		read_mode.trycount = mode->trycount;
		read_mode.spindlctrl = mode->spindlctrl;
		stream_error = 0;
	}
	if (command == STM_SEEKF) {
		if (!sceCdSC(CD_SC_GET_STREAM, &drive_error))
			return 0;
		CpuSuspendIntr(&state);
		next_lsn = lsn;
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
		starting = STREAM_SEEKING;
		CpuResumeIntr(state);
		return 1;
	}
	if (command == STM_SEEK) {
		CpuSuspendIntr(&state);
		vCancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		started = 1;
		size = 0;
		command = STM_START;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		vCancelAlarm(sync_timeout_alarm_cb, &alarm_clock);
	}
	dst = addr;
	if (command == STM_START) {
		CpuSuspendIntr(&state);
		vCancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		started = 1;
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		vCancelAlarm(sync_timeout_alarm_cb, &alarm_clock);
		banks = size / bank_bytes;
		if (size % bank_bytes)
			banks++;
		for (write_bank = 0; write_bank < banks; write_bank++) {
			result = sceCdRead0(next_lsn, bank_sectors, buffer, (sceCdRMode *)&read_mode);
			sceCdSync(CD_SYNC_TIMEOUT);
			sceCdSC(CD_SC_GET_STREAM, &drive_error);
			if (drive_error || !result) {
				sceCdSC(CD_STREAM_OFF, &drive_error);
				return 0;
			}
			next_lsn += bank_sectors;
			full[write_bank] = 1;
		}
		starting = STREAM_STARTING;
		sceCdSC(CD_STREAM_IOP, &drive_error);
		if (!sceCdNop()) {
			sceCdSC(CD_STREAM_OFF, &drive_error);
			return 0;
		}
	}
	CpuSuspendIntr(&state);
	result = -1;
	remaining = size;
	for (i = 0; i < size;) {
		if (!full[read_bank]) {
			TRACE_OVERRUN();
			previous = read_bank;
			if (++read_bank >= bank_count)
				read_bank = 0;
			if (!full[read_bank])
				read_bank = previous;
			result = i;
			break;
		}
		if (read_offset >= bank_bytes) {
			read_offset = 0;
			full[read_bank] = 0;
			previous = read_bank;
			if (++read_bank >= bank_count)
				read_bank = 0;
			if (!full[read_bank] || write_bank == read_bank) {
				read_bank = previous;
				TRACE_OVERRUN();
				result = i;
				break;
			}
		}
		length = CD_SECTOR_BYTES;
		if (remaining < length)
			length = remaining;
		optimized_memcpy(dst, buffer + read_bank * bank_bytes + read_offset, CD_SECTOR_BYTES);
		i += length;
		dst += length;
		read_offset += length;
		remaining -= length;
	}
	if (result == -1)
		result = size;
	CpuResumeIntr(state);
	if (started)
		return 1;
	if (sceCdSC(CD_SC_GET_STREAM, &drive_error) != CD_STREAM_IOP && !result && !stream_error)
		stream_error = STREAM_INACTIVE;
	*error = stream_error ? stream_error : 0;
	stream_error = 0;
	return result;
}

/* The drive calls this on completion. A full ring or a busy drive defers
 * the next request to an alarm, using the same callback. */
static u_int read_done(void *arg)
{
	int error, type;
	u_int retry_lsn, i;

	TRACE(("Intr Read call\n"));
	iCancelAlarm(sync_timeout_alarm_cb, &alarm_clock);
	iCancelAlarm(read_done, &alarm_clock);
	sceCdSC(CD_SC_GET_STREAM, &error);
	type = sceCdGetDiskType();
	if (!error && type != SCECdPS2DVD && type != SCECdPS2CD && type != SCECdPS2CDDA && type != SCECdPSCD
	    && type != SCECdPSCDDA)
		error = SCECdErREADCF;
	alarm_clock.hi = 0;
	if (starting)
		retries = 0;
	if (starting || error || retries) {
		TRACE(("Stm Rtry %d wait 20(sec)\n", retries));
		alarm_clock.low = MSEC_TO_SYSCLOCK(START_TIMEOUT_MS);
	} else {
		alarm_clock.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_STM_TIMEOUT, &error));
	}
	if (error) {
		TRACE(("IOP Stream read Error code= 0x%02x retry= %d\n", error, retries));
		if (error == SCECdErREAD || error == SCECdErABRT) {
			TRACE(("On err %08x\n", error));
			if (retries)
				stream_error = error;
			retries = RETRY_COUNT;
		} else {
			stream_error = error;
			retries = 1;
		}
	}
	/* Approach the failed sector in steps, ending at the requested LSN. */
	if (retries) {
		retries--;
		retry_lsn = target_lsn - retries * RETRY_SECTORS;
		if (retry_lsn < RETRY_SECTORS)
			retry_lsn = target_lsn + RETRY_COUNT * RETRY_SECTORS;
		TRACE(("Stm Rtry Start Tgt=%d Cur= %d\n", target_lsn, retry_lsn));
		if (sceCdRead0(retry_lsn, bank_sectors, buffer + write_bank * bank_bytes, (sceCdRMode *)&read_mode)) {
			iSetAlarm(&alarm_clock, sync_timeout_alarm_cb, &alarm_clock);
		} else {
			alarm_clock.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
			if (iSetAlarm(&alarm_clock, read_done, &alarm_clock) && !sceCdNop())
				sceCdSC(CD_STREAM_OFF, &error);
			retries++;
		}
		return 0;
	}
	if (!starting) {
		int previous;

		full[write_bank] = 1;
		previous = write_bank;
		if (++write_bank >= bank_count)
			write_bank = 0;
		if (full[write_bank] || read_bank == write_bank) {
			write_bank = previous;
			full[write_bank] = 0;
			TRACE(("read Full %d %d %d %d %d gp %d pp %d spn %d\n", BANK_STATUS, read_mode.spindlctrl));
			alarm_clock.low = MSEC_TO_SYSCLOCK(FULL_DELAY_MS);
			if (iSetAlarm(&alarm_clock, read_done, &alarm_clock) && !sceCdNop())
				sceCdSC(CD_STREAM_OFF, &error);
			return 0;
		}
	}
	if (starting == STREAM_SEEKING) {
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
	}
	starting = 0;
	target_lsn = next_lsn;
	if (sceCdRead0(next_lsn, bank_sectors, buffer + write_bank * bank_bytes, (sceCdRMode *)&read_mode)) {
		iSetAlarm(&alarm_clock, sync_timeout_alarm_cb, &alarm_clock);
	} else {
		alarm_clock.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
		if (iSetAlarm(&alarm_clock, read_done, &alarm_clock) && !sceCdNop())
			sceCdSC(CD_STREAM_OFF, &error);
		retries = 1;
	}
	next_lsn += bank_sectors;
	return 0;
}
