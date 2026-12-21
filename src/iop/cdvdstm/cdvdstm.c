/* CDVDSTM: cdrom_stm and the stream read into IOP memory. */

#include "stream.h"
#include <ioman.h>
#include <errno.h>
#include <kerror.h>

static char __ps2_libinfo__[16] = "PsIIcdvdstm 2349"; /* unused, but part of the layout */
ModuleInfo Module = { "cdvd_st_driver", 0x0201 };
extern struct _iop_library _exp_cdvdstm;
int stream_verbose = 0;
static int stream_priority = 81;    /* unused, but part of the layout */
static int unloading = 0;
static volatile u_int buffer_sectors = 0;   /* unused, but part of the layout */
static volatile u_int bank_bytes = 0;
static volatile u_int bank_count = 0;
static u_char *volatile buffer = NULL;
static volatile u_int bank_sectors = 0;
static int drive_error = 0;
static volatile int stream_error = 0;
static int retries = 0;

static int stm_init(), stm_deinit(), stm_devctl(), stm_nulldev();
static long long stm_nulldev64();

static iop_device_ops_t stm_device_ops = {
	stm_init,
	stm_deinit,
	stm_nulldev,      /* format */
	stm_nulldev,      /* open */
	stm_nulldev,      /* close */
	stm_nulldev,      /* read */
	stm_nulldev,      /* write */
	stm_nulldev,      /* lseek */
	stm_nulldev,      /* ioctl */
	stm_nulldev,      /* remove */
	stm_nulldev,      /* mkdir */
	stm_nulldev,      /* rmdir */
	stm_nulldev,      /* dopen */
	stm_nulldev,      /* dclose */
	stm_nulldev,      /* dread */
	stm_nulldev,      /* getstat */
	stm_nulldev,      /* chstat */
	stm_nulldev,      /* rename */
	stm_nulldev,      /* chdir */
	stm_nulldev,      /* sync */
	stm_nulldev,      /* mount */
	stm_nulldev,      /* umount */
	stm_nulldev64,    /* lseek64 */
	stm_devctl,
	stm_nulldev,      /* symlink */
	stm_nulldev,      /* readlink */
	stm_nulldev,      /* ioctl2 */
};

sceCdRMode default_mode;
static u_int target_lsn;
static int device_sema;
static int stream_event;
static volatile u_char full[MAX_BANKS];
static volatile u_int next_lsn;
static volatile int write_bank;
static volatile int read_bank;
static volatile u_int read_offset;
static volatile sceCdRMode read_mode;
static volatile int starting;
static SysClock alarm_clock;

static u_int read_done(void *arg);

static int iop_stream(u_int lsn, u_int size, void *addr, int command, sceCdRMode *mode, u_int *error);

static int cancel_alarm(u_int (*callback)(void *), void *arg)
{
	int ret;

	if (!QueryIntrContext())
		ret = CancelAlarm(callback, arg);
	else
		ret = iCancelAlarm(callback, arg);
	return ret;
}

static int signal_reader(void)
{
	int ret;

	if (QueryIntrContext())
		ret = iSetEventFlag(stream_event, INTR_EF_STREAM);
	else
		ret = SetEventFlag(stream_event, INTR_EF_STREAM);
	return ret;
}

static int suspend_reader(void)
{
	int ret;

	if (QueryIntrContext())
		ret = iClearEventFlag(stream_event, ~INTR_EF_STREAM);
	else
		ret = ClearEventFlag(stream_event, ~INTR_EF_STREAM);
	return ret;
}

int cdvdstm_dummyentry(void)
{
	VERBOSE_PRINTF(1, ("Dummy Entry Called\n"));
	return 0;
}

int cdvdstm_termcall(void)
{
	cdstm_devctl req;
	int result[8];

	req.posszarg1 = 0;
	req.posszarg2 = 0;
	req.buffer = NULL;
	req.cmdid = STM_STOP;
	req.rmode.datapattern = SCECdSecS2048;
	req.rmode.spindlctrl = SCECdSpinMax;
	req.rmode.trycount = 0;
	ee_stream(&req, sizeof(req) - sizeof(req.error), result);
	sceCdStStop();
	return 0;
}

static u_int read_timeout(void *arg)
{
	SysClock *clock = arg;

	Kprintf("Stm Iop Read Time Out %d(msec)\n", clock->low / IOP_TICKS_PER_MS);
	return !sceCdBreak();
}

static int read_bytes(u_int size, u_char *dst, int blocking, u_int *error)
{
	int status;
	u_long bits;
	u_int last_error;
	int total, count;
	u_int saved_error;

	TRACE(("sceCdStream0 call read size= %d mode= %d addr= %08x\n", size, blocking, dst));
	if (!sceCdSC(CD_SC_GET_STREAM, &status))
		return 0;
	total = 0;
	saved_error = 0;
	if (blocking) {
		signal_reader();
		do {
			WaitEventFlag(stream_event, INTR_EF_STREAM, WEF_AND, &bits);
			count = iop_stream(0, size - total, dst + total, STM_FETCH, &default_mode, &last_error);
			if (size - total != count)
				suspend_reader();
			total += count;
			if (last_error)
				saved_error = last_error;
			TRACE(("sceCdStream0 BLK cur_size= %d req_size= %d err 0x%x\n", total, size, last_error));
		} while (total != size && (!last_error || count));
		*error = saved_error;
	} else {
		return iop_stream(0, size, dst, STM_FETCH, &default_mode, error);
	}
	return total;
}

static int read_sectors(u_int sectors, void *dst, int blocking, u_int *error)
{
	return read_bytes(sectors * CD_SECTOR_BYTES, dst, blocking, error) / CD_SECTOR_BYTES;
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
		cancel_alarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		sceCdSync(CD_SYNC_WAIT);
		cancel_alarm(read_timeout, &alarm_clock);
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
		bank_sectors = lsn / size; /* NOTE: bug: a zero bank count divides by zero. */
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
		cancel_alarm(read_done, &alarm_clock);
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
		cancel_alarm(read_timeout, &alarm_clock);
		return 1;
	}
	if (command == STM_START) {
		read_mode.datapattern = mode->datapattern;
		read_mode.trycount = mode->trycount;
		read_mode.spindlctrl = mode->spindlctrl;
		stream_error = 0;
	}
	if (command != STM_FETCH)
		lsn = sceCdSC(CD_SC_DUAL_LSN, (int *)&lsn);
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
		cancel_alarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		started = 1; /* redundant as written */
		size = 0;
		command = STM_START;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		cancel_alarm(read_timeout, &alarm_clock);
	}
	dst = addr;
	if (command == STM_START) {
		CpuSuspendIntr(&state);
		cancel_alarm(read_done, &alarm_clock);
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
		cancel_alarm(read_timeout, &alarm_clock);
		banks = size / bank_bytes; /* NOTE: bug: fewer sectors than banks gives a zero divisor. */
		if (size % bank_bytes)
			banks++;
		for (write_bank = 0; write_bank < banks; write_bank++) {
			result = sceCdRE(next_lsn, bank_sectors, buffer,
			    (sceCdRMode *)&read_mode); /* NOTE: bug: prefills only the first bank. */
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
		optimized_memcpy(dst, buffer + read_bank * bank_bytes + read_offset,
		    CD_SECTOR_BYTES); /* NOTE: bug: a short read overruns dst. */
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
	iCancelAlarm(read_timeout, &alarm_clock);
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
		TRACE(("Stm Rtry stmstart:%d err:%02x retry:%d\n", starting, error, retries));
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
	/* Approach the failed sector in steps. */
	if (retries) {
		retries--;
		retry_lsn = target_lsn - retries * RETRY_SECTORS;
		if (retry_lsn < RETRY_SECTORS) /* NOTE: bug: unsigned subtraction can wrap past this test. */
			retry_lsn = target_lsn
			    + RETRY_COUNT * RETRY_SECTORS; /* NOTE: bug: skips targets below 16 even on the last try. */
		TRACE(("Stm Rtry Start Tgt=%d Cur= %d\n", target_lsn, retry_lsn));
		if (sceCdRE(retry_lsn, bank_sectors, buffer + write_bank * bank_bytes, (sceCdRMode *)&read_mode)) {
			iSetAlarm(&alarm_clock, read_timeout, &alarm_clock);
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
	if (sceCdRE(next_lsn, bank_sectors, buffer + write_bank * bank_bytes, (sceCdRMode *)&read_mode)) {
		iSetAlarm(&alarm_clock, read_timeout, &alarm_clock);
	} else {
		alarm_clock.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
		if (iSetAlarm(&alarm_clock, read_done, &alarm_clock) && !sceCdNop())
			sceCdSC(CD_STREAM_OFF, &error);
		retries = 1;
	}
	next_lsn += bank_sectors;
	return 0;
}

static int stm_init(void)
{
	struct SemaParam param;

	param.attr = SA_THPRI;
	param.initCount = 1;
	param.maxCount = 1;
	param.option = 0;
	device_sema = CreateSema(&param);
	return 0;
}

static int stm_deinit(void)
{
	SignalSema(device_sema);
	DeleteSema(device_sema);
	return 0;
}

static int stm_devctl(iop_file_t *file, const char *name, int cmd, void *arg, u_int arglen, void *out, u_int outlen)
{
	cdstm_devctl *req;
	int ret = 0;

	WaitSema(device_sema);
	if (unloading) {
		SignalSema(device_sema);
		return -EIO;
	}
	req = arg;
	switch (cmd) {
	case STM_DEVCTL:
		if (req->cmdid == STM_PAUSE || req->cmdid == STM_RESUME || req->cmdid == STM_INIT
		    || req->cmdid == STM_STOP)
			signal_reader();
		*(int *)out =
		    iop_stream(req->posszarg1, req->posszarg2, req->buffer, req->cmdid, &req->rmode, &req->error);
		break;
	case STM_DEVCTL_READ:
		*(int *)out = read_sectors(req->posszarg2, req->buffer, req->cmdid, &req->error);
		break;
	case STM_DEVCTL_EE:
		ee_stream(arg, arglen, out);
		break;
	default:
		printf("Un-support devctl %08x\n", cmd);
		ret = -EIO;
	}
	SignalSema(device_sema);
	return ret;
}

static int stm_nulldev(void)
{
	printf("nulldev0 call\n");
	return -EIO;
}

static long long stm_nulldev64(void)
{
	printf("nulldev0 call\n");
	return -EIO;
}

static iop_device_t stm_device = { "cdrom_stm", IOP_DT_FS | IOP_DT_FSEXT, 1, "CD-ROM_STM ", &stm_device_ops };

int start(int argc, char **argv)
{
	int status, state, ret;

	if (argc >= 0) {
		if (RegisterLibraryEntries(&_exp_cdvdstm))
			return NO_RESIDENT_END;
		DelDrv("cdrom_stm");
		if (AddDrv(&stm_device)) {
			stm_deinit();
			return NO_RESIDENT_END;
		}
		stream_event = sceCdSC(CD_SC_INTR_EVENT, &status);
		return REMOVABLE_RESIDENT_END;
	}
	if (sceCdSC(CD_SC_GET_STREAM, &status))
		return REMOVABLE_RESIDENT_END;
	unloading = 1;
	DelDrv("cdrom_stm");
	CpuSuspendIntr(&state);
	ret = ReleaseLibraryEntries(&_exp_cdvdstm);
	CpuResumeIntr(state);
	if (!ret || ret == KE_LIBRARY_NOTFOUND)
		return NO_RESIDENT_END;
	unloading = 0;
	return REMOVABLE_RESIDENT_END;
}
