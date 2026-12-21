/* The EE stream transfers the data of each bank by SIF DMA. */

#include "stream.h"
#include <sif.h>

static int drive_error = 0;
static volatile u_int buffer_sectors = 0;   /* unused, but part of the layout */
static volatile u_int bank_bytes = 0;
static volatile u_int bank_count = 0;
static u_char *volatile buffer = NULL;
static volatile u_int bank_sectors = 0;
static volatile int stream_error = 0;
static int retries = 0;

static sceSifDmaData dma;
static u_int target_lsn;
static volatile u_char full[MAX_BANKS];
static volatile u_int next_lsn;
static volatile int write_bank;
static volatile int read_bank;
static volatile u_int read_offset;
static volatile sceCdRMode read_mode;
static volatile int starting;
static SysClock alarm_clock;

static u_int read_done(void *arg);

static u_int read_timeout(void *arg)
{
	SysClock *clock = arg;
	int timeout = clock->low / IOP_TICKS_PER_MS;

	Kprintf("Stm EE Read Time Out %d(msec)\n", timeout);
	sceCdSC(CD_SC_READ_TIMEOUT, &timeout);
	return !sceCdBreak();
}

void ee_stream(cdstm_devctl *req, int arglen, void *out)
{
	int result;
	int state;
	u_int i;
	u_int lsn;
	u_int size, remaining, length, dma_id;
	int previous, banks, command, started = 0;
	u_char *addr;

	addr = req->buffer;
	size = req->posszarg2;
	command = req->cmdid;
	lsn = req->posszarg1;
	size *= CD_SECTOR_BYTES;
	if (starting == STREAM_SEEKING && command != STM_SEEKF && command != STM_STOP) {
		result = 0;
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_RESUME) {
		sceCdSC(CD_STREAM_EE, &drive_error);
		if (!sceCdNop()) {
			sceCdSC(CD_STREAM_OFF, &drive_error);
			result = 0;
		} else {
			result = 1;
		}
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_PAUSE) {
		CpuSuspendIntr(&state);
		CancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		sceCdSync(CD_SYNC_WAIT);
		result = 1;
		memcpy(out, &result, sizeof(result));
		CancelAlarm(read_timeout, &alarm_clock);
		return;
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
		i *= bank_bytes / CD_SECTOR_BYTES;
		memcpy(out, &i, sizeof(i));
		return;
	}
	if (command == STM_INIT) {
		sceCdstm1Cb((void (*)(int))read_done);
		/* STM_INIT supplies the capacity in sectors and the number of banks. */
		buffer_sectors = lsn;
		{
			u_int sectors =
			    lsn / (size / CD_SECTOR_BYTES); /* NOTE: bug: a zero bank count divides by zero. */
			bank_sectors = sectors;
			bank_bytes = sectors * CD_SECTOR_BYTES;
		}
		buffer = addr;
		bank_count = size / CD_SECTOR_BYTES;  /* NOTE: bug: no check against MAX_BANKS */
		printf("Stream Buffer 1Bank %dbyte %dbanks %dbyte used\n", bank_bytes, bank_count,
		    bank_bytes * bank_count);
		result = 1;
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_STOP) {
		CpuSuspendIntr(&state);
		starting = 0;
		CancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		sceCdBreak();
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		result = 1;
		memcpy(out, &result, sizeof(result));
		sceCdSync(CD_SYNC_WAIT);
		drive_error = 0;
		sceCdSC(CD_SC_SET_ERROR, &drive_error);
		CancelAlarm(read_timeout, &alarm_clock);
		return;
	}
	if (command == STM_START) {
		read_mode.datapattern = req->rmode.datapattern;
		read_mode.trycount = req->rmode.trycount;
		read_mode.spindlctrl = req->rmode.spindlctrl;
		stream_error = 0;
	}
	if (command != STM_FETCH)
		lsn = sceCdSC(CD_SC_DUAL_LSN, (int *)&lsn);
	if (command == STM_SEEKF) {
		if (!sceCdSC(CD_SC_GET_STREAM, &drive_error)) {
			result = 0;
			memcpy(out, &result, sizeof(result));
			return;
		}
		CpuSuspendIntr(&state);
		next_lsn = lsn;
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
		starting = STREAM_SEEKING;
		CpuResumeIntr(state);
		result = 1;
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_SEEK) {
		started = 1; /* redundant as written */
		CpuSuspendIntr(&state);
		CancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		size = 0;
		command = STM_START;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		CancelAlarm(read_timeout, &alarm_clock);
	}
	if (command == STM_START) {
		CpuSuspendIntr(&state);
		CancelAlarm(read_done, &alarm_clock);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(state);
		started = 1;
		for (i = 0; i < bank_count; i++)
			full[i] = 0;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		CancelAlarm(read_timeout, &alarm_clock);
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
				result = 0;
				memcpy(out, &result, sizeof(result));
				return;
			}
			next_lsn += bank_sectors;
			full[write_bank] = 1;
		}
		starting = STREAM_STARTING;
		sceCdSC(CD_STREAM_EE, &drive_error);
		if (!sceCdNop()) {
			sceCdSC(CD_STREAM_OFF, &drive_error);
			result = 0;
			memcpy(out, &result, sizeof(result));
			return;
		}
	}
	result = -1;
	remaining = size;
	while (remaining) {
		if (!full[read_bank]) {
			TRACE_OVERRUN();
			CpuSuspendIntr(&state);
			previous = read_bank;
			if (++read_bank >= bank_count)
				read_bank = 0;
			if (!full[read_bank])
				read_bank = previous;
			result = size - remaining;
			CpuResumeIntr(state);
			break;
		}
		{
			u_int available = bank_bytes - read_offset;

			length = remaining;
			if (available < length)
				length = available;
		}
		dma.data = (u_int)(buffer + read_bank * bank_bytes + read_offset);
		dma.addr = (u_int)addr;
		dma.size = length;
		dma.mode = 0;
		if (length) {
			for (;;) {
				CpuSuspendIntr(&state);
				dma_id = sceSifSetDma(&dma, 1);
				CpuResumeIntr(state);
				if (dma_id)
					break;
				DelayThread(DMA_RETRY_US);
			}
			read_offset += length;
			while (sceSifDmaStat(dma_id) >= 0)
				;
		}
		if (read_offset >= bank_bytes) {
			CpuSuspendIntr(&state);
			read_offset = 0;
			full[read_bank] = 0;
			previous = read_bank;
			if (++read_bank >= bank_count)
				read_bank = 0;
			if (!full[read_bank] || write_bank == read_bank) {
				read_bank = previous;
				CpuResumeIntr(state);
				TRACE_OVERRUN();
				remaining -= length;
				result = size - remaining;
				break;
			}
			CpuResumeIntr(state);
		}
		remaining -= length;
		addr += length;
	}
	if (result == -1)
		result = size;
	result /= CD_SECTOR_BYTES;
	if (started) {
		result = 1;
	} else {
		if (sceCdSC(CD_SC_GET_STREAM, &drive_error) != CD_STREAM_EE && !result && !stream_error)
			stream_error = STREAM_INACTIVE;
		/* The EE gets the sectors in the low halfword and the error in the high one. */
		if (stream_error) {
			result &= STREAM_COUNT_MASK;
			result |= stream_error << STREAM_ERROR_SHIFT;
			stream_error = 0;
		}
	}
	memcpy(out, &result, sizeof(result));
}

/* The drive calls this on completion. A full ring or a busy drive defers
 * the next request to an alarm, using the same callback. */
static u_int read_done(void *arg)
{
	int type;
	u_int retry_lsn, i;

	TRACE(("Intr EE Stm Read call\n"));
	iCancelAlarm(read_timeout, &alarm_clock);
	iCancelAlarm(read_done, &alarm_clock);
	sceCdSC(CD_SC_GET_STREAM, &drive_error);
	type = sceCdGetDiskType();
	if (!drive_error && type != SCECdPS2DVD && type != SCECdPS2CD && type != SCECdPS2CDDA && type != SCECdPSCD
	    && type != SCECdPSCDDA)
		drive_error = SCECdErREADCF;
	alarm_clock.hi = 0;
	if (starting)
		retries = 0;
	if (starting || drive_error || retries) {
		alarm_clock.low = MSEC_TO_SYSCLOCK(START_TIMEOUT_MS);
	} else {
		alarm_clock.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_STM_TIMEOUT, &drive_error));
	}
	if (drive_error) {
		TRACE(("EE Stream read LBN= %d Error code= 0x%02x retry= %d\n", target_lsn, drive_error, retries));
		if (drive_error == SCECdErREAD || drive_error == SCECdErABRT) {
			if (retries) {
				TRACE(("On Retry retry %d err %08x\n", retries, drive_error));
				stream_error = drive_error;
			}
			retries = RETRY_COUNT;
		} else {
			stream_error = drive_error;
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
		if (sceCdRE(retry_lsn, bank_sectors, buffer + write_bank * bank_bytes, (sceCdRMode *)&read_mode)) {
			iSetAlarm(&alarm_clock, read_timeout, &alarm_clock);
		} else {
			TRACE(("Stm Read Call fail\n"));
			alarm_clock.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
			if (iSetAlarm(&alarm_clock, read_done, &alarm_clock) && !sceCdNop())
				sceCdSC(CD_STREAM_OFF, &drive_error);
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
				sceCdSC(CD_STREAM_OFF, &drive_error);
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
		TRACE(("Stm Read Call1 fail\n"));
		alarm_clock.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
		if (iSetAlarm(&alarm_clock, read_done, &alarm_clock) && !sceCdNop())
			sceCdSC(CD_STREAM_OFF, &drive_error);
		retries = 1;
	}
	next_lsn += bank_sectors;
	return 0;
}
