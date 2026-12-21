/* CDVDFSV: the EE's CD/DVD servers. The S commands can run while the
 * N command thread is waiting for a read or a DMA transfer to finish. */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <kerror.h>
#include <loadcore.h>
#include <sif.h>
#include <sifrpc.h>
#include <cdvdman.h>
#include <cdvdstm.h>
#include <cdvdstream.h>
#include <cdvdfsv.h>
#include <cdvdman_227.h>

static char __ps2_libinfo__[16] = "PsIIcdvdfsv 2349"; /* unused, but part of the layout */
ModuleInfo Module = { "cdvd_ee_driver", 0x021b };
extern struct _iop_library _exp_cdvdfsv;

#include <cdvdreg.h>

enum {
	MAIN_THREAD,
	CONTROL_THREAD,
	COMMAND_THREAD,
	THREAD_COUNT
};
enum {
	RAW_CD,
	RAW_DVD
};

#define DEFAULT_PRIORITY    81
#define PRIORITY_OPTION     "thpri="
#define MAIN_STACK_SIZE     0x800
#define RPC_STACK_SIZE      0x1900
#define GET_DEBUG_LEVEL     0x80
#define READ_PROGRESS_US    8000
#define READY_POLL_US       2000

#define CHUNK_SECTORS       16

#define VERBOSE_PRINTF(level, args)     if (verbose >= (level)) printf args
#define VERBOSE_KPRINTF(level, args)    if (verbose >= (level)) Kprintf args
#define TRACE(args)                     VERBOSE_PRINTF(1, args)

static int priority = DEFAULT_PRIORITY;
static int verbose = 0;
static int spin_control = -1;
static int suppress_power = 0;
static int unloading = 0;
static int ncmd_busy = 0;
static int scmd_busy = 0;
static int retry_distance = 0;  /* chunks from the requested LSN */
static int retry_pass = 0;

/* The RPC thread and the drive completion callback share the stream state. */
static volatile u_int buffer_sectors = 0;   /* unused, but part of the layout */
static volatile u_int bank_bytes = 0;
static volatile u_int bank_count = 0;
static u_char *volatile stream_buffer = NULL;
static volatile u_int bank_sectors = 0;
static int drive_error = 0;
static volatile int stream_error = 0;
static int stream_retries = 0;

u_char *read_buffers[2];
u_char *toc_read_buffer;    /* unused, but part of the layout */

static sceSifDmaData checked_dma, checked_progress;
static sceSifDmaData sector_dma[CHUNK_SECTORS + 1];
static sceSifDmaData chain_dma;
static sceSifDmaData chain_list[CHUNK_SECTORS + 1];
static sceSifDmaData chain_progress;
static sceSifDmaData stream_dma;
static u_int target_lsn;
static sceSifDmaData toc_dma;
static SysClock read_alarm;
static int drive_event;
static int threads[THREAD_COUNT];
static struct cd_init_reply init_result;
static struct cd_rdata edges;
static sceSifQueueData command_queue, control_queue;
static sceSifServeData init_server, search_server, ncmd_server, ready_server, scmd_server;
static int search_result[4];
static u_int read_position;
static int read_error;
static volatile u_char bank_full[MAX_BANKS];
static volatile u_int next_lsn;
static volatile int write_bank;
static volatile int read_bank;
static volatile u_int read_offset;
static volatile sceCdRMode read_mode;
static volatile int starting;
static int ready_result[4];
static union cd_ncmd_reply ncmd_result;
static union cd_rpc_reply scmd_result;
static int scmd_buffer[260];
static int ncmd_buffer[256];
static int init_buffer[4];
static struct cd_search search_buffer;
static int ready_buffer[4];
u_char extra_buffer[(CHUNK_SECTORS + 1) * CD_RAW_BYTES];

static int init_servers(void);
static int main_thread(void *arg);
static void parse_args(int argc, char **argv);
static void power_loop(void);
static u_int data_read_complete(void *arg);
static int control_thread(void *arg);
static int command_thread(void *arg);

static int remove_servers(void)
{
	int i;

	sceSifRemoveRpc(&init_server, &control_queue);
	sceSifRemoveRpc(&ready_server, &control_queue);
	sceSifRemoveRpc(&scmd_server, &control_queue);
	sceSifRemoveRpc(&search_server, &command_queue);
	sceSifRemoveRpc(&ncmd_server, &command_queue);
	sceSifRemoveRpcQueue(&control_queue);
	sceSifRemoveRpcQueue(&command_queue);
	unloading = 1;
	suppress_power = 1;
	for (i = 0; i < THREAD_COUNT; i++) {
		TerminateThread(threads[i]);
		DeleteThread(threads[i]);
	}
	return 1;
}

int start(int argc, char **argv)
{
	int state;
	int ret;

	if (argc >= 0) {
		if (RegisterLibraryEntries(&_exp_cdvdfsv))
			return NO_RESIDENT_END;
		read_buffers[0] = sceGetFsvRbuf();
		read_buffers[1] = extra_buffer;
		parse_args(argc, argv);
		init_servers();
		return REMOVABLE_RESIDENT_END;
	}
	if (ncmd_busy || scmd_busy || !remove_servers())
		return REMOVABLE_RESIDENT_END;
	CpuSuspendIntr(&state);
	ret = ReleaseLibraryEntries(&_exp_cdvdfsv);
	CpuResumeIntr(state);
	if (!ret || ret == KE_LIBRARY_NOTFOUND)
		return NO_RESIDENT_END;
	Kprintf("ReleaseLibraryEntries Error code %d\n", ret);
	return REMOVABLE_RESIDENT_END;
}

static int init_servers(void)
{
	struct ThreadParam thread;
	bootmode_t *boot;

	FlushDcache();
	boot = QueryBootMode(BOOT_MODE_ILOADP);
	if (boot && (boot->data[0] & ILOADP_NO_FILEIO)) {
		printf(" No cdvd driver \n");
		return 1;
	}
	CpuEnableIntr();
	thread.attr = TH_C;
	thread.entry = (void (*)())main_thread;
	thread.stackSize = MAIN_STACK_SIZE;
	thread.option = 0;
	thread.initPriority = priority - 1;
	threads[MAIN_THREAD] = CreateThread(&thread);
	if (threads[MAIN_THREAD] > 0) {
		StartThread(threads[MAIN_THREAD], 0);
		return 0;
	}
	return 1;
}

static int main_thread(void *arg)
{
	struct ThreadParam command, control;
	int control_id, command_id;

	if (!sceSifCheckInit())
		sceSifInit();
	sceSifInitRpc(0);
	printf("cdvd driver module version 0.1.1 (C)SCEI\n");
	control.attr = TH_C;
	control.entry = (void (*)())control_thread;
	control.stackSize = RPC_STACK_SIZE;
	control.option = 0;
	control.initPriority = priority;
	control_id = CreateThread(&control);
	StartThread(control_id, 0);
	threads[CONTROL_THREAD] = control_id;
	command.attr = TH_C;
	command.entry = (void (*)())command_thread;
	command.stackSize = RPC_STACK_SIZE;
	command.option = 0;
	command.initPriority = priority;
	command_id = CreateThread(&command);
	StartThread(command_id, 0);
	threads[COMMAND_THREAD] = command_id;
	power_loop();
	ExitDeleteThread();
	return 0;
}

int *cdvdfsv_dummyentry(int code)
{
	TRACE(("Dummy Entry Called\n"));
	if (code == GET_DEBUG_LEVEL)
		return &verbose;
	return NULL;
}

static void parse_args(int argc, char **argv)
{
	int i, value;

	priority = DEFAULT_PRIORITY;
	for (i = 1; i < argc; i++) {
		if (!strncmp(argv[i], PRIORITY_OPTION, sizeof(PRIORITY_OPTION) - 1)) {
			value = strtol(argv[i] + sizeof(PRIORITY_OPTION) - 1, NULL, 10);
			if (value < USER_HIGHEST_PRIORITY || value > USER_LOWEST_PRIORITY) {
				printf("Cdvdfsv:thpri=%d Illegal priority\n", value);
				value = DEFAULT_PRIORITY;
			}
			if (value == USER_HIGHEST_PRIORITY)
				value++;
			priority = value;
		}
	}
}

int sceCdChangeThreadPriority(int value)
{
	struct ThreadInfo info;

	if (value < USER_HIGHEST_PRIORITY || value > USER_LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if (value == USER_HIGHEST_PRIORITY)
		value++;
	ReferThreadStatus(TH_SELF, &info);  /* NOTE: bug: the caller's priority, read here, is never restored */
	ChangeThreadPriority(TH_SELF, USER_HIGHEST_PRIORITY - 1);
	ChangeThreadPriority(threads[MAIN_THREAD], value - 1);
	ChangeThreadPriority(threads[COMMAND_THREAD], value);
	ChangeThreadPriority(threads[CONTROL_THREAD], value);
	return 0;
}

static void *init_rpc(u_int fno, void *buffer, int size)
{
	int unused;

	TRACE(("sceCdInit call\n"));
	sceCdInit(*(int *)buffer);
	spin_control = -1;
	if (verbose)
		init_result.debug = CD_DEBUG_ON;
	else
		init_result.debug = 0;
	init_result.server_version = Module.version;
	init_result.driver_version = sceCdSC(CD_SC_VERSION, &unused);
	TRACE(("sceCdInit end\n"));
	init_result.result = 1;
	return &init_result;
}

static void rpc_break(void *in, int size, struct cd_sreply *out)
{
	TRACE(("sceCdAbort call\n"));
	sceCdBreak();
	out->result = 1;
}

static void *search_rpc(u_int fno, void *buffer, int size)
{
	static sceSifDmaData search_dma;
	struct cd_search *request = buffer;
	int result, state;

	TRACE(("search file name %s call struct_siz %d\n", request->name, size));
	if (size == sizeof(*request)) {
		result = sceCdSearchFile(&request->file, request->name);
		search_dma.data = (u_int)request;
		search_dma.addr = (u_int)request->dest;
		search_dma.size = sizeof(request->file);
	} else {
		struct cd_search_old *legacy = buffer;

		printf("Warning sceCdSearchFile: Called from Old liblary.\n");
		result = sceCdSearchFile(&request->file, legacy->name);
		search_dma.data = (u_int)request;
		search_dma.addr = (u_int)legacy->dest;
		search_dma.size = sizeof(legacy->file);
	}
	search_dma.mode = 0;
	CpuSuspendIntr(&state);
	sceSifSetDma(&search_dma, 1);
	CpuResumeIntr(state);
	search_result[0] = result;
	return search_result;
}

static u_int read_timeout(void *arg)
{
	SysClock *clock = arg;
	int ms = clock->low / IOP_TICKS_PER_MS;

	Kprintf("Read Time Out %d(msec)\n", ms);
	sceCdSC(CD_SC_READ_TIMEOUT, &ms);
	return !sceCdBreak();
}

#define TRACE_READ_ERROR(result)                          \
    TRACE(("Read error return code %d error code %x cmd error %d\n", sceCdCheckCmd(), sceCdGetError(), result))

#define SET_DMA(transfer, src, dest, length)                               \
    {                                                                      \
        (transfer).data = (u_int)(src);                                    \
        (transfer).addr = (u_int)(dest);                                   \
        (transfer).size = (length);                                        \
        (transfer).mode = 0;                                               \
    }

#define START_DMA(transfer, id, state)                    \
    do {                                                  \
        CpuSuspendIntr(&(state));                         \
        (id) = sceSifSetDma(&(transfer), 1);              \
        CpuResumeIntr(state);                             \
    } while (!(id))

static void read_iop(union cd_read_request *buffer, int size, int *out)
{
	static sceSifDmaData progress_dma;
	struct cd_read_arg *request;
	int unused, intr_state, result;
	u_int dma_id;

	request = &buffer->read;
	read_error = SCECdErREADCFR;
	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	SET_DMA(progress_dma, &read_position, request->progress, sizeof(read_position));

	TRACE(("sceCdReadIOPm addr= 0x%08x sector= %d\n", request->buffer, request->sectors));
	result = sceCdRead(request->lsn, request->sectors, request->buffer, &request->mode);
	while (sceCdSync(CD_SYNC_CHECK)) {
		read_position = sceCdGetReadPos();
		START_DMA(progress_dma, dma_id, intr_state);
		DelayThread(READ_PROGRESS_US);
		while (sceSifDmaStat(dma_id) >= 0)
			;
	}
	if (sceCdGetError() || !result) {
		if (!result)
			sceCdSC(CD_SC_SET_ERROR, &read_error);
		TRACE_READ_ERROR(result);
	}
}

#define CHECK_SECTOR_ID     1
#define ID_RETRY_STEPS      3
#define MAX_RETRIES         5

#define SECTOR_BYTES(pattern, bytes)                      \
    switch (pattern) {                                    \
    case SCECdSecS2048:                                   \
        (bytes) = CD_SECTOR_BYTES;                        \
        break;                                            \
    case SCECdSecS2328:                                   \
        (bytes) = CD_SUBHEADER_BYTES;                     \
        break;                                            \
    case SCECdSecS2340:                                   \
        (bytes) = CD_RAW_BYTES;                           \
        break;                                            \
    default:                                              \
        (bytes) = CD_SECTOR_BYTES;                        \
        break;                                            \
    }

/* SIF DMA needs a word-aligned source. Slide an unaligned payload
 * to the beginning of the IOP buffer before sending it. */
#define SET_READ_DMA(transfer, src, dest, skip, length)                    \
    {                                                                      \
        if ((skip) & (sizeof(u_int) - 1)) {                                \
            optimized_memcpy((src), (src) + (skip), (length));             \
            (transfer).data = (u_int)(src);                                \
        } else {                                                           \
            (transfer).data = (u_int)((src) + (skip));                     \
        }                                                                  \
        (transfer).addr = (u_int)(dest);                                   \
        (transfer).size = (length);                                        \
        (transfer).mode = 0;                                               \
    }

/* Each data transfer also reports the byte position to the EE. */
#define SEND_PROGRESS(transfer, progress, id, state)      \
    do {                                                  \
        CpuSuspendIntr(&(state));                         \
        (id) = sceSifSetDma(&(transfer), 1);              \
        sceSifSetDma(&(progress), 1);                     \
        CpuResumeIntr(state);                             \
    } while (!(id))

#define APPLY_SPIN(mode)                                  \
    if (spin_control != -1) {                             \
        TRACE(("spin chg= %d\n", spin_control));          \
        (mode)->spindlctrl = spin_control;                \
    }

/* The EE copies the two partial cache lines from the reply. Send the
 * complete lines between them directly by DMA. Each read stops at the
 * next 16-sector boundary unless the rest fits in one buffer. A nonzero
 * sector offset needs one more sector to cover the same payload. */
static void read_ee_direct(union cd_read_request *buffer, int size, u_char *out)
{
	static sceSifDmaData data_dma, ee_progress;
	int unused, intr_state;
	u_int byte_offset, head_bytes, tail_bytes;
	u_int dest_addr;
	u_char *head_addr, *tail_addr;
	int dma_pending;
	u_int lsn, end_lsn, sectors, sector_size;
	struct cd_read_arg *request;
	sceCdRMode *mode;
	u_char *dest, *ee_dest;
	u_int total_bytes, dma_bank;
	u_int bytes_left, sector_offset, chunk_lsn, sector_count;
	u_int chunk_bytes, pending_bytes, i, dma_id;
	int fill_bank, result;

	request = &buffer->read;
	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	read_error = SCECdErREADCFR;
	dest = request->buffer;
	sectors = request->sectors;
	lsn = request->lsn;
	SET_DMA(ee_progress, &read_position, request->progress, sizeof(read_position));
	mode = &request->mode;
	SECTOR_BYTES(mode->datapattern, sector_size);
	APPLY_SPIN(mode);
	total_bytes = sector_size * sectors;
	end_lsn = request->lsn + request->sectors;
	byte_offset = 0;

	dest_addr = (u_int)dest;
	if (dest_addr & (CD_EE_CACHE_LINE - 1)) {
		head_bytes = (dest_addr & -CD_EE_CACHE_LINE) + CD_EE_CACHE_LINE - dest_addr;
	} else {
		head_bytes = 0;
	}
	head_addr = dest;
	ee_dest = dest + head_bytes;
	bytes_left = ((u_int)(dest + total_bytes) & -CD_EE_CACHE_LINE) - (u_int)ee_dest;
	tail_addr = ee_dest + bytes_left;
	tail_bytes = dest + total_bytes - tail_addr;
	sector_offset = 0;

	if (head_bytes) {
		sector_count = 2;
		if (lsn + byte_offset / sector_size + sector_count > end_lsn)
			sector_count = 1;
		TRACE(("0 CD_READ LBN= %d sectors= %d all= %d\n", lsn + byte_offset / sector_size, sector_count,
		    sectors));
		result = sceCdRead0(lsn + byte_offset / sector_size, sector_count, read_buffers[0], mode);
		sceCdSync(CD_SYNC_TIMEOUT);
		if (sceCdGetError() || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			TRACE_READ_ERROR(result);
			head_bytes = 0;
			goto finish;
		}
		for (i = 0; i < head_bytes; i++)
			edges.head[i] = read_buffers[0][i];
		byte_offset += head_bytes;
	}

	fill_bank = 0;
	dma_pending = 0;
	pending_bytes = 0;

	while (bytes_left) {
		APPLY_SPIN(mode);
		sector_offset = byte_offset % sector_size;
		chunk_lsn = lsn + byte_offset / sector_size;
		if (bytes_left > CHUNK_SECTORS * sector_size) {
			if (chunk_lsn % CHUNK_SECTORS) {
				sector_count = CHUNK_SECTORS - chunk_lsn % CHUNK_SECTORS;
				chunk_bytes = sector_size * sector_count;
				if (sector_offset)
					sector_count++;
			} else {
				sector_count = CHUNK_SECTORS;
				chunk_bytes = CHUNK_SECTORS * sector_size;
				if (sector_offset)
					sector_count++;
			}
		} else {
			u_int sectors_needed = bytes_left / sector_size;

			if (bytes_left % sector_size)
				sectors_needed++;
			chunk_bytes = bytes_left;
			sector_count = sectors_needed + (sector_offset != 0);
		}

		if (chunk_lsn + sector_count > end_lsn)
			sector_count = end_lsn - (lsn + byte_offset / sector_size);
		result = sceCdRead0(chunk_lsn, sector_count, read_buffers[fill_bank], mode);
		if (result)
			SetAlarm(&read_alarm, read_timeout, &read_alarm);

		if (dma_pending) {
			dma_bank = fill_bank ^ 1;
			SET_READ_DMA(data_dma, read_buffers[dma_bank], ee_dest, sector_offset, pending_bytes);
			read_position = byte_offset - pending_bytes;
			SEND_PROGRESS(data_dma, ee_progress, dma_id, intr_state);
			ee_dest += pending_bytes;
		}
		/* Finish the previous DMA before reusing its buffer. */
		if (dma_pending) {
			while (sceSifDmaStat(dma_id) >= 0)
				;
		}
		sceCdSync(CD_SYNC_WAIT);
		CancelAlarm(read_timeout, &read_alarm);
		if (sceCdGetError() || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			TRACE_READ_ERROR(result);
			goto finish;
		}
		pending_bytes = chunk_bytes;
		bytes_left -= chunk_bytes;
		fill_bank ^= 1;
		dma_pending = 1;
		byte_offset += pending_bytes;
	}

	/* Send the last buffer after the drive finishes. */
	dma_bank = fill_bank ^ 1;
	SET_READ_DMA(data_dma, read_buffers[dma_bank], ee_dest, sector_offset, pending_bytes);
	read_position = byte_offset - pending_bytes;
	SEND_PROGRESS(data_dma, ee_progress, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;

	if (tail_bytes) {
		sector_count = 2;
		sector_offset = byte_offset % sector_size;
		if (lsn + byte_offset / sector_size + sector_count > end_lsn)
			sector_count = 1;
		TRACE(("2 CD_READ LBN= %d sectors= %d\n", lsn + byte_offset / sector_size, sector_count));
		result = sceCdRead0(lsn + byte_offset / sector_size, sector_count, read_buffers[0], mode);
		sceCdSync(CD_SYNC_TIMEOUT);
		if (sceCdGetError() || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			tail_bytes = 0;
			TRACE_READ_ERROR(result);
		}
		for (i = 0; i < tail_bytes; i++)
			edges.tail[i] = read_buffers[0][sector_offset + i];
		byte_offset += tail_bytes;
	}
finish:
	edges.head_size = head_bytes;
	edges.tail_size = tail_bytes; /* NOTE: bug: failed reads can send stale tail bytes. */
	edges.head_dest = head_addr;
	edges.tail_dest = tail_addr;
	read_position = byte_offset;
	SET_DMA(data_dma, &edges, request->edges, sizeof(edges));
	SEND_PROGRESS(data_dma, ee_progress, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	spin_control = -1;
	TRACE(("read end\n"));
	memcpy(out, &byte_offset, sizeof(byte_offset));
}

/* A bad sector number starts another pass, approaching the requested
 * sector from two chunks away and then one. */
static int read_raw_sectors(u_int lsn, u_int sectors, u_char *data, sceCdRMode *mode, int is_dvd, int check_sector_id)
{
	static int dvd_layer;
	sceCdlLOCCD pos;
	int unused, result;
	u_int i, sector_lsn;

	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	read_error = SCECdErREADCF;
	retry_distance = 0;
	retry_pass = 0;
	for (;;) {
		if (lsn < ID_RETRY_STEPS * CHUNK_SECTORS) {
			if (!is_dvd)
				result = sceCdRead0(lsn + CHUNK_SECTORS * retry_distance, sectors, data, mode);
			else
				result = sceCdRV(lsn + CHUNK_SECTORS * retry_distance, sectors, data, mode);
		} else {
			if (!is_dvd)
				result = sceCdRead0(lsn - CHUNK_SECTORS * retry_distance, sectors, data, mode);
			else
				result = sceCdRV(lsn - CHUNK_SECTORS * retry_distance, sectors, data, mode);
		}
		if (result)
			SetAlarm(&read_alarm, read_timeout, &read_alarm);
		sceCdSync(CD_SYNC_NCMD);
		CancelAlarm(read_timeout, &read_alarm);
		if (sceCdGetError() || !result || retry_pass >= MAX_RETRIES) {
			TRACE_READ_ERROR(result);
			if ((!result || retry_pass >= MAX_RETRIES) && !sceCdGetError())
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			return 0;
		}
		for (i = 0; i < sectors; i++) {
			if (!is_dvd) {
				pos.minute = data[i * CD_RAW_BYTES];
				pos.second = data[i * CD_RAW_BYTES + 1];
				pos.sector = data[i * CD_RAW_BYTES + 2];
				sector_lsn = sceCdPosToInt(&pos);
			} else {
				sector_lsn = data[i * DVD_RAW_BYTES + 3];
				sector_lsn += data[i * DVD_RAW_BYTES + 2] << 8;
				sector_lsn += data[i * DVD_RAW_BYTES + 1] << 16;
				dvd_layer = data[i * DVD_RAW_BYTES] & 1;
				sector_lsn -= DVD_PSN_BASE;
			}
			if (sector_lsn != lsn + i)
				break;
		}
		/* The second layer of a DVD is read at full speed, without the check. */
		if (dvd_layer && is_dvd)
			mode->spindlctrl = SCECdSpinMax;
		if (i == sectors || (dvd_layer && is_dvd) || !check_sector_id)
			return 1;
		if (!retry_distance) {
			retry_pass++;
			retry_distance = ID_RETRY_STEPS;
		}
		retry_distance--;
	}
}

/* Check the IDs in the raw sectors before returning data. Raw CD reads
 * need one DMA, whole payloads use a DMA list to skip the sector headers,
 * and partial payloads are packed together in the IOP buffer. */
static void read_ee_checked(union cd_read_request *buffer, int size, u_char *out, int is_dvd, int check_sector_id)
{
	static sceCdRMode raw_mode;
	u_int raw_bytes[2] = { CD_RAW_BYTES, DVD_RAW_BYTES };
	int unused, intr_state;
	u_int byte_offset, head_bytes, tail_bytes;
	u_int dest_addr;
	u_char *head_addr, *ee_dest, *tail_addr;
	int requested_pattern;
	u_int lsn, end_lsn, sectors, sector_size;
	struct cd_read_arg *request;
	u_char *dest, *src, *dst;
	u_int total_bytes, bytes_left, sector_offset;
	u_int chunk_lsn, sector_count;
	u_int chunk_bytes, dma_bytes, dma_id, dma_count;
	u_int i, raw_offset, copied;

	request = &buffer->read;
	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	dest = request->buffer;
	sectors = request->sectors;
	lsn = request->lsn;
	memcpy(&raw_mode, &request->mode, sizeof(raw_mode));
	SET_DMA(checked_progress, &read_position, request->progress, sizeof(read_position));
	if (!is_dvd) {
		requested_pattern = raw_mode.datapattern;
		SECTOR_BYTES(requested_pattern, sector_size);
		raw_mode.datapattern = SCECdSecS2340;
	} else {
		sector_size = CD_SECTOR_BYTES;
		raw_mode.datapattern = SCECdSecS2048;
		requested_pattern = SCECdSecS2048;
	}
	if (spin_control != -1)
		raw_mode.spindlctrl = spin_control;
	total_bytes = sector_size * sectors;
	end_lsn = request->lsn + request->sectors;
	byte_offset = 0;

	dest_addr = (u_int)dest;
	if (dest_addr & (CD_EE_CACHE_LINE - 1)) {
		head_bytes = (dest_addr & -CD_EE_CACHE_LINE) + CD_EE_CACHE_LINE - dest_addr;
	} else {
		head_bytes = 0;
	}
	head_addr = dest;
	ee_dest = dest + head_bytes;
	bytes_left = ((u_int)(dest + total_bytes) & -CD_EE_CACHE_LINE) - (u_int)ee_dest;
	tail_addr = ee_dest + bytes_left;
	tail_bytes = dest + total_bytes - tail_addr;
	VERBOSE_KPRINTF(1, ("Read_dvd-rom lsn= %d\n", lsn));
	VERBOSE_KPRINTF(1, ("f psize= %d bsize= %d ssize= %d\n", head_bytes, bytes_left, tail_bytes));

	if (head_bytes) {
		sector_count = 2;
		if (lsn + byte_offset / sector_size + sector_count > end_lsn)
			sector_count = 1;
		TRACE(("0 CD_READ LBN= %d sectors= %d all= %d\n", lsn + byte_offset / sector_size, sector_count,
		    sectors));
		if (!read_raw_sectors(lsn + byte_offset / sector_size, sector_count, read_buffers[0], &raw_mode, is_dvd,
		        check_sector_id)) {
			head_bytes = 0;
			bytes_left = 0;
			goto finish;
		}
		raw_offset = CD_HEADER_BYTES;
		if (requested_pattern == SCECdSecS2340 && !is_dvd) {
			for (i = 0; i < head_bytes; i++)
				edges.head[i] = read_buffers[0][i];
		} else {
			for (i = 0; i < head_bytes; i++) {
				if (i && !(i % sector_size))
					raw_offset += raw_bytes[is_dvd] - sector_size;
				edges.head[i] = read_buffers[0][raw_offset++];
			}
		}
		byte_offset += head_bytes;
	}

	while (bytes_left) {
		if (spin_control != -1)
			raw_mode.spindlctrl = spin_control;
		sector_offset = byte_offset % sector_size;
		chunk_lsn = lsn + byte_offset / sector_size;
		if (bytes_left > CHUNK_SECTORS * sector_size) {
			if (chunk_lsn % CHUNK_SECTORS) {
				sector_count = CHUNK_SECTORS - chunk_lsn % CHUNK_SECTORS;
				chunk_bytes = sector_size * sector_count;
				dma_bytes = chunk_bytes;
				if (sector_offset)
					sector_count++;
			} else {
				sector_count = CHUNK_SECTORS;
				chunk_bytes = CHUNK_SECTORS * sector_size;
				dma_bytes = chunk_bytes;
				if (sector_offset)
					sector_count++;
			}
		} else {
			u_int sectors_needed = bytes_left / sector_size;

			chunk_bytes = bytes_left;
			dma_bytes = bytes_left;
			if (bytes_left % sector_size)
				sectors_needed++;
			sector_count = sectors_needed + (sector_offset != 0);
		}

		if (chunk_lsn + sector_count > end_lsn)
			sector_count = end_lsn - (lsn + byte_offset / sector_size);
		if (!read_raw_sectors(chunk_lsn, sector_count, read_buffers[0], &raw_mode, is_dvd, check_sector_id)) {
			bytes_left = 0;
			goto finish;
		}
		read_position = byte_offset;
		if (requested_pattern == SCECdSecS2340 && !is_dvd) {
			SET_READ_DMA(checked_dma, read_buffers[0], ee_dest, sector_offset, dma_bytes);
			read_position = byte_offset - dma_bytes; /* NOTE: bug: the first progress report wraps. */
			SEND_PROGRESS(checked_dma, checked_progress, dma_id, intr_state);
		} else if (!sector_offset) {
			dma_count = dma_bytes / sector_size;
			for (i = 0; i < dma_count; i++) {
				sector_dma[i].size = sector_size;
				sector_dma[i].mode = 0;
				sector_dma[i].data = (u_int)&read_buffers[0][i * raw_bytes[is_dvd] + CD_HEADER_BYTES];
				sector_dma[i].addr = (u_int)(ee_dest + i * sector_size);
			}
			do {
				CpuSuspendIntr(&intr_state);
				dma_id = sceSifSetDma(sector_dma, dma_count);
				sceSifSetDma(&checked_progress, 1);
				CpuResumeIntr(intr_state);
			} while (!dma_id);
		} else {
			/* Pack a whole chunk in place, even when only part goes to the EE. */
			copied = sector_size - sector_offset;
			dst = read_buffers[0];
			src = dst + (sector_offset + CD_HEADER_BYTES);
			optimized_memcpy(dst, src, copied);
			dst += copied;
			src += copied;
			src += raw_bytes[is_dvd] - sector_size;

			/* Now count whole sectors. Step over the payload and then
             * the gap before the next payload. */
			for (copied = 0; copied < CHUNK_SECTORS - 1; copied++) {
				optimized_memcpy(dst, src, sector_size);
				src += sector_size;
				src += raw_bytes[is_dvd] - sector_size;
				dst += sector_size;
			}

			optimized_memcpy(dst, src, sector_offset);
			SET_DMA(checked_dma, read_buffers[0], ee_dest, dma_bytes);
			SEND_PROGRESS(checked_dma, checked_progress, dma_id, intr_state);
		}
		while (sceSifDmaStat(dma_id) >= 0)
			;
		bytes_left -= chunk_bytes;
		ee_dest += dma_bytes;
		byte_offset += chunk_bytes;
	}

	if (tail_bytes) {
		sector_count = 2;
		sector_offset = byte_offset % sector_size;
		if (lsn + byte_offset / sector_size + sector_count > end_lsn)
			sector_count = 1;
		TRACE(("2 CD_READ LBN= %d sectors= %d\n", lsn + byte_offset / sector_size, sector_count));
		if (!read_raw_sectors(lsn + byte_offset / sector_size, sector_count, read_buffers[0], &raw_mode, is_dvd,
		        check_sector_id)) {
			bytes_left = 0;
			goto finish;
		}
		if (requested_pattern == SCECdSecS2340 && !is_dvd) {
			for (i = 0; i < tail_bytes; i++)
				edges.tail[i] = read_buffers[0][sector_offset + i];
		} else if (!sector_offset) {
			raw_offset = CD_HEADER_BYTES;
			for (i = 0; i < tail_bytes; i++) {
				if (i) {
					if (!(i % sector_size))
						raw_offset += raw_bytes[is_dvd] - sector_size;
					if (!(i % CD_SECTOR_BYTES))         /* redundant as written */
						raw_offset += DVD_RAW_BYTES - CD_SECTOR_BYTES;
				}
				edges.tail[i] = read_buffers[0][raw_offset++];
			}
		} else {
			copied = sector_size - sector_offset;
			dst = edges.tail;
			src = read_buffers[0] + (sector_offset + CD_HEADER_BYTES);
			for (i = 0; i < tail_bytes;) {
				if (i % sector_size == copied)
					src += raw_bytes[is_dvd] - sector_size;
				i++;
				*dst++ = *src++;
			}
		}
		byte_offset += tail_bytes;
	}
finish:
	edges.head_size = head_bytes;
	edges.tail_size = tail_bytes; /* NOTE: bug: failed reads can send stale tail bytes. */
	edges.head_dest = head_addr;
	edges.tail_dest = tail_addr;
	TRACE(("b psize= %d bsize= %d ssize= %d\n", head_bytes, bytes_left, tail_bytes));
	read_position = byte_offset;
	SET_DMA(checked_dma, &edges, request->edges, sizeof(edges));
	SEND_PROGRESS(checked_dma, checked_progress, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	spin_control = -1;
	TRACE(("read end\n"));
	memcpy(out, &byte_offset, sizeof(byte_offset));
}

/* Alternate the two read buffers so the previous chunk travels to
 * the EE while the drive fills the next one. */
static int read_chain_entry_direct(u_int lsn, u_int sectors, u_char *dest, sceCdRMode *mode)
{
	int unused, intr_state;
	u_int sector_size, bytes_left, byte_offset;
	u_int chunk_lsn, chunk_bytes, sector_count, pending_bytes;
	u_int dma_id;
	int result, success, dma_pending, fill_bank;
	u_char *ee_dest;

	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	read_error = SCECdErREADCFR;
	success = 1;
	SECTOR_BYTES(mode->datapattern, sector_size);

	bytes_left = sector_size * sectors;
	byte_offset = 0;
	ee_dest = dest;

	fill_bank = 0;
	dma_pending = 0;
	pending_bytes = 0;

	while (bytes_left) {
		chunk_lsn = lsn + byte_offset / sector_size;
		if (bytes_left > CHUNK_SECTORS * sector_size) {
			if (chunk_lsn % CHUNK_SECTORS) {
				sector_count = CHUNK_SECTORS - chunk_lsn % CHUNK_SECTORS;
				chunk_bytes = sector_size * sector_count;
			} else {
				sector_count = CHUNK_SECTORS;
				chunk_bytes = CHUNK_SECTORS * sector_size;
			}
		} else {
			sector_count = bytes_left / sector_size;
			if (bytes_left % sector_size)
				sector_count++;
			chunk_bytes = bytes_left;
		}
		result = sceCdRead0(chunk_lsn, sector_count, read_buffers[fill_bank], mode);
		if (result)
			SetAlarm(&read_alarm, read_timeout, &read_alarm);

		if (dma_pending) {
			SET_DMA(chain_dma, read_buffers[fill_bank ^ 1], ee_dest, pending_bytes);
			START_DMA(chain_dma, dma_id, intr_state);
			ee_dest += pending_bytes;
		}
		/* Finish the previous DMA before reusing its buffer. */
		if (dma_pending) {
			while (sceSifDmaStat(dma_id) >= 0)
				;
		}
		sceCdSync(CD_SYNC_WAIT);
		CancelAlarm(read_timeout, &read_alarm);
		if (sceCdGetError() || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			TRACE_READ_ERROR(result);
			success = 0;
			goto done;
		}
		pending_bytes = chunk_bytes;
		byte_offset += chunk_bytes;
		bytes_left -= chunk_bytes;
		fill_bank ^= 1;
		dma_pending = 1;
	}
	SET_DMA(chain_dma, read_buffers[fill_bank ^ 1], ee_dest, pending_bytes);
	START_DMA(chain_dma, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
done:
	return success;
}

/* Chain destinations are already aligned. Each DMA descriptor starts
 * after the header, even for a full raw sector. */
static int read_chain_entry_ee(u_int lsn, u_int sectors, u_char *dest, sceCdRMode *mode, int is_dvd,
    int check_sector_id)
{
	sceCdRMode raw;
	int unused, intr_state;
	u_int sector_size, bytes_left, byte_offset;
	u_int chunk_lsn, chunk_bytes, sector_count, dma_bytes;
	u_int dma_id, i, dma_count;
	int success = 1;

	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &unused));
	memcpy(&raw, mode, sizeof(raw));
	if (!is_dvd) {
		SECTOR_BYTES(raw.datapattern, sector_size);
		raw.datapattern = SCECdSecS2340;
	} else {
		sector_size = CD_SECTOR_BYTES;
		raw.datapattern = SCECdSecS2048;
	}
	bytes_left = sector_size * sectors;
	byte_offset = 0;

	while (bytes_left) {
		chunk_lsn = lsn + byte_offset / sector_size;
		if (bytes_left > CHUNK_SECTORS * sector_size) {
			if (chunk_lsn % CHUNK_SECTORS) {
				sector_count = CHUNK_SECTORS - chunk_lsn % CHUNK_SECTORS;
				chunk_bytes = sector_size * sector_count;
				dma_bytes = chunk_bytes;
			} else {
				chunk_bytes = CHUNK_SECTORS * sector_size;
				dma_bytes = chunk_bytes;
				sector_count = CHUNK_SECTORS;
			}
		} else {
			sector_count = bytes_left / sector_size;
			chunk_bytes = bytes_left;
			dma_bytes = bytes_left;
			if (bytes_left % sector_size)
				sector_count++;
		}
		if (!read_raw_sectors(chunk_lsn, sector_count, read_buffers[0], &raw, is_dvd, check_sector_id)) {
			success = 0;
			break;
		}
		dma_count = dma_bytes / sector_size;
		for (i = 0; i < dma_count; i++) {
			chain_list[i].size =
			    sector_size; /* NOTE: bug: a 2340-byte read runs 12 bytes past the sector. */
			chain_list[i].mode = 0;
			if (!is_dvd)
				chain_list[i].data = (u_int)&read_buffers[0][i * CD_RAW_BYTES + CD_HEADER_BYTES];
			else
				chain_list[i].data = (u_int)&read_buffers[0][i * DVD_RAW_BYTES + CD_HEADER_BYTES];
			chain_list[i].addr = (u_int)(dest + i * sector_size);
		}
		do {
			CpuSuspendIntr(&intr_state);
			dma_id = sceSifSetDma(chain_list, dma_count);
			CpuResumeIntr(intr_state);
		} while (!dma_id);
		while (sceSifDmaStat(dma_id) >= 0)
			;
		dest += dma_bytes;
		bytes_left -= chunk_bytes;
		byte_offset += chunk_bytes;
	}
	return success;
}

static void read_chain(union cd_read_request *buffer, int size, int *out)
{
	struct cd_rchain_arg *request;
	int unused, intr_state;
	u_int i, dma_id, sector_size;
	sceCdRMode *mode;
	int result;

	read_error = SCECdErREADCFR;
	request = &buffer->chain;
	read_position = 0;
	SET_DMA(chain_progress, &read_position, request->progress, sizeof(read_position));
	mode = &request->mode;
	SECTOR_BYTES(mode->datapattern, sector_size);

	/* Each entry selects EE or IOP memory with the low bit of its address. */
	for (i = 0; i < CD_RCHAIN_MAX; i++) {
		u_int addr, lsn, sectors;

		addr = request->chain[i].buffer;
		lsn = request->chain[i].lbn;
		sectors = request->chain[i].sectors;

		if (lsn == -1 || sectors == -1 || addr == -1)
			break;
		if (addr & CD_RCHAIN_IOP) {
			addr &= ~CD_RCHAIN_IOP;
			TRACE(("ReadChain lsn= %d nsec= %d buf= %08x secsize= %d\n", lsn, sectors, addr,
			    mode->datapattern));
			result = sceCdRead(lsn, sectors, (void *)addr, mode);
			if (result == 1) {
				sceCdSync(CD_SYNC_WAIT);
				result = !sceCdGetError();
			} else {
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			}
		} else {
			TRACE(("ReadChain EE  Memory addr= 0x%08x sector= %d\n", lsn, sectors));
			if (CDVDreg_TYPE == SCECdPS2DVD) {
				if (mode->spindlctrl == SCECdSpinNom) {
					if (!sceCdSC(CD_SC_CD36KEY, &unused)) {
						result = read_chain_entry_ee(lsn, sectors, (void *)addr, mode, RAW_DVD,
						    CHECK_SECTOR_ID);
						goto report;
					}
					if (mode->spindlctrl == SCECdSpinNom)   /* redundant as written */
						mode->spindlctrl = SCECdSpinStm;
				}
			} else {
				if (!sceCdSC(CD_SC_CD36KEY, &unused)) {
					result = read_chain_entry_ee(lsn, sectors, (void *)addr, mode, RAW_CD,
					    CHECK_SECTOR_ID);
					goto report;
				}
				if (mode->spindlctrl == SCECdSpinNom)
					mode->spindlctrl = SCECdSpinStm;
			}
			result = read_chain_entry_direct(lsn, sectors, (void *)addr, mode);
		}
report:
		if (!result) {
			TRACE(("ReadChain error code= 0x%02x\n", sceCdGetError()));
			break;
		}
		read_position += sectors * sector_size;
		START_DMA(chain_progress, dma_id, intr_state);
		while (sceSifDmaStat(dma_id) >= 0)
			;
	}
}

#define BANK_STATUS bank_full[0], bank_full[1], bank_full[2], bank_full[3], bank_full[4], write_bank, read_bank
#define TRACE_OVERRUN() VERBOSE_KPRINTF(1, ("CD read buffer over run %d %d %d %d %d gp %d pp %d\n", BANK_STATUS))

/* The drive callback fills write_bank. The EE consumes read_bank by DMA,
 * starting at read_offset within that bank. A fast seek defers the ring
 * reset to the callback, after the outstanding read has finished. */
static void stream_data(cdstm_devctl *request, int size, u_char *out)
{
	int result;
	int intr_state;
	u_int i, lsn;
	u_int request_bytes, bytes_left, dma_bytes, dma_id;
	int previous_bank, prefill_banks, command, started = 0;
	u_char *dest;

	dest = request->buffer;
	request_bytes = request->posszarg2;
	command = request->cmdid;
	lsn = request->posszarg1;
	request_bytes *= CD_SECTOR_BYTES;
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
		CpuSuspendIntr(&intr_state);
		CancelAlarm(data_read_complete, &read_alarm);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(intr_state);
		sceCdSync(CD_SYNC_WAIT);
		result = 1;
		memcpy(out, &result, sizeof(result));
		CancelAlarm(read_timeout, &read_alarm);
		return;
	}
	/* Count consecutive full banks up to the one the drive is filling. */
	if (command == STM_STAT) {
		int bank = read_bank;
		int producer = write_bank;

		if (!bank_full[bank]) {
			previous_bank = bank++;
			if (bank >= bank_count)
				bank = 0;
			if (!bank_full[bank])
				bank = previous_bank;
		}
		for (i = 0; i < bank_count; i++) {
			if (!bank_full[bank] || producer == bank)
				break;
			if (++bank >= bank_count)
				bank = 0;
		}
		i *= bank_bytes / CD_SECTOR_BYTES;
		memcpy(out, &i, sizeof(i));
		return;
	}
	if (command == STM_INIT) {
		u_int sectors;

		sceCdstm1Cb((void (*)(int))data_read_complete);
		/* STM_INIT supplies the capacity in sectors and the number of banks. */
		buffer_sectors = lsn;
		sectors = lsn / (request_bytes / CD_SECTOR_BYTES);
		bank_sectors = sectors;
		bank_bytes = sectors * CD_SECTOR_BYTES;
		stream_buffer = dest;
		bank_count = request_bytes / CD_SECTOR_BYTES;  /* NOTE: bug: no check against MAX_BANKS */
		printf("Stream Buffer 1Bank %dbyte %dbanks %dbyte used\n", bank_bytes, bank_count,
		    bank_bytes * bank_count);
		result = 1;
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_STOP) {
		CpuSuspendIntr(&intr_state);
		starting = 0;
		CancelAlarm(data_read_complete, &read_alarm);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(intr_state);
		sceCdBreak();
		for (i = 0; i < bank_count; i++)
			bank_full[i] = 0;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		result = 1;
		memcpy(out, &result, sizeof(result));
		sceCdSync(CD_SYNC_WAIT);
		drive_error = 0;
		sceCdSC(CD_SC_SET_ERROR, &drive_error);
		CancelAlarm(read_timeout, &read_alarm);
		return;
	}
	if (command == STM_START) {
		read_mode.datapattern = request->rmode.datapattern;
		read_mode.trycount = request->rmode.trycount;
		read_mode.spindlctrl = request->rmode.spindlctrl;
		stream_error = 0;
	}
	if (command == STM_SEEKF) {
		if (!sceCdSC(CD_SC_GET_STREAM, &drive_error)) {
			result = 0;
			memcpy(out, &result,
			    sizeof(result)); /* NOTE: bug: the success reply overwrites this failure. */
		}
		CpuSuspendIntr(&intr_state);
		next_lsn = lsn;
		for (i = 0; i < bank_count; i++)
			bank_full[i] = 0;
		starting = STREAM_SEEKING;
		CpuResumeIntr(intr_state);
		result = 1;
		memcpy(out, &result, sizeof(result));
		return;
	}
	/* A normal seek restarts the stream without prefilling any banks. */
	if (command == STM_SEEK) {
		started = 1;
		CpuSuspendIntr(&intr_state);
		CancelAlarm(data_read_complete, &read_alarm);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(intr_state);
		request_bytes = 0;
		command = STM_START;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		CancelAlarm(read_timeout, &read_alarm);
	}
	if (command == STM_START) {
		CpuSuspendIntr(&intr_state);
		CancelAlarm(data_read_complete, &read_alarm);
		sceCdSC(CD_STREAM_OFF, &drive_error);
		CpuResumeIntr(intr_state);
		started = 1;
		for (i = 0; i < bank_count; i++)
			bank_full[i] = 0;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		sceCdSync(CD_SYNC_WAIT);
		CancelAlarm(read_timeout, &read_alarm);
		prefill_banks = request_bytes / bank_bytes;
		if (request_bytes % bank_bytes)
			prefill_banks++;
		for (write_bank = 0; write_bank < prefill_banks; write_bank++) {
			result = sceCdRead0(next_lsn, bank_sectors, stream_buffer,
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
			bank_full[write_bank] = 1;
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
	bytes_left = request_bytes;
	while (bytes_left) {
		if (!bank_full[read_bank]) {
			TRACE_OVERRUN();
			CpuSuspendIntr(&intr_state);
			previous_bank = read_bank;
			if (++read_bank >= bank_count)
				read_bank = 0;
			if (!bank_full[read_bank])
				read_bank = previous_bank;
			result = request_bytes - bytes_left;
			CpuResumeIntr(intr_state);
			break;
		}
		{
			u_int available = bank_bytes - read_offset;

			dma_bytes = bytes_left;
			if (available < dma_bytes)
				dma_bytes = available;
		}
		SET_DMA(stream_dma, stream_buffer + read_bank * bank_bytes + read_offset, dest, dma_bytes);
		if (dma_bytes) {
			do {
				CpuSuspendIntr(&intr_state);
				dma_id = sceSifSetDma(&stream_dma, 1);
				CpuResumeIntr(intr_state);
				DelayThread(DMA_RETRY_US);
			} while (!dma_id);
			read_offset += dma_bytes;
			while (sceSifDmaStat(dma_id) >= 0)
				;
		}
		if (read_offset >= bank_bytes) {
			CpuSuspendIntr(&intr_state);
			read_offset = 0;
			bank_full[read_bank] = 0;
			previous_bank = read_bank;
			if (++read_bank >= bank_count)
				read_bank = 0;
			if (!bank_full[read_bank] || write_bank == read_bank) {
				read_bank = previous_bank;
				CpuResumeIntr(intr_state);
				TRACE_OVERRUN();
				bytes_left -= dma_bytes;
				result = request_bytes - bytes_left;
				break;
			}
			CpuResumeIntr(intr_state);
		}
		bytes_left -= dma_bytes;
		dest += dma_bytes;
	}
	if (result == -1)
		result = request_bytes;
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
static u_int data_read_complete(void *arg)
{
	int type;
	u_int retry_lsn, i;

	VERBOSE_KPRINTF(1, ("Intr Read call\n"));
	iCancelAlarm(read_timeout, &read_alarm);
	iCancelAlarm(data_read_complete, &read_alarm);
	sceCdSC(CD_SC_GET_STREAM, &drive_error);
	type = sceCdGetDiskType();
	if (!drive_error && type != SCECdPS2DVD && type != SCECdPS2CD && type != SCECdPS2CDDA && type != SCECdPSCD
	    && type != SCECdPSCDDA)
		drive_error = SCECdErREADCF;
	read_alarm.hi = 0;
	if (starting)
		stream_retries = 0;
	if (starting || drive_error || stream_retries) {
		read_alarm.low = MSEC_TO_SYSCLOCK(START_TIMEOUT_MS);
	} else {
		read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_STM_TIMEOUT, &drive_error));
	}
	if (drive_error) {
		VERBOSE_KPRINTF(1,
		    ("EE Stream read LBN= %d Error code= 0x%02x retry= %d\n", target_lsn, drive_error, stream_retries));
		if (drive_error == SCECdErREAD || drive_error == SCECdErABRT) {
			if (stream_retries) {
				VERBOSE_KPRINTF(1, ("On Retry retry %d err %08x\n", stream_retries, drive_error));
				stream_error = drive_error;
			}
			stream_retries = RETRY_COUNT;
		} else {
			stream_error = drive_error;
			stream_retries = 1;
		}
	}
	/* Approach the failed sector in steps. */
	if (stream_retries) {
		stream_retries--;
		retry_lsn = target_lsn - stream_retries * RETRY_SECTORS;
		if (retry_lsn < RETRY_SECTORS) /* NOTE: bug: an unsigned subtraction can wrap past this test. */
			retry_lsn = target_lsn
			    + RETRY_COUNT * RETRY_SECTORS; /* NOTE: bug: skips targets below 16 even on the last try. */
		VERBOSE_KPRINTF(1,
		    ("Stm Rtry Start Tgt=%d Cur= %d adr= %08x\n", target_lsn, retry_lsn,
		        stream_buffer + write_bank * bank_bytes));
		if (sceCdRead0(retry_lsn, bank_sectors, stream_buffer + write_bank * bank_bytes,
		        (sceCdRMode *)&read_mode)) {
			iSetAlarm(&read_alarm, read_timeout, &read_alarm);
		} else {
			VERBOSE_KPRINTF(1, ("Stm Read Call fail\n"));
			read_alarm.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
			if (iSetAlarm(&read_alarm, data_read_complete, &read_alarm) && !sceCdNop())
				sceCdSC(CD_STREAM_OFF, &drive_error);
			stream_retries++;
		}
		return 0;
	}
	if (!starting) {
		int previous_bank;

		bank_full[write_bank] = 1;
		previous_bank = write_bank;
		if (++write_bank >= bank_count)
			write_bank = 0;
		if (bank_full[write_bank] || read_bank == write_bank) {
			write_bank = previous_bank;
			bank_full[write_bank] = 0;
			VERBOSE_KPRINTF(1,
			    ("read Full %d %d %d %d %d gp %d pp %d spn %d\n", BANK_STATUS, read_mode.spindlctrl));
			read_alarm.low = MSEC_TO_SYSCLOCK(FULL_DELAY_MS);
			if (iSetAlarm(&read_alarm, data_read_complete, &read_alarm) && !sceCdNop())
				sceCdSC(CD_STREAM_OFF, &drive_error);
			return 0;
		}
	}
	if (starting == STREAM_SEEKING) {
		read_offset = 0;
		read_bank = 0;
		write_bank = 0;
		for (i = 0; i < bank_count; i++)
			bank_full[i] = 0;
	}
	starting = 0;
	target_lsn = next_lsn;
	if (sceCdRead0(next_lsn, bank_sectors, stream_buffer + write_bank * bank_bytes, (sceCdRMode *)&read_mode)) {
		iSetAlarm(&read_alarm, read_timeout, &read_alarm);
	} else {
		VERBOSE_KPRINTF(1, ("Stm Read Call1 fail\n"));
		read_alarm.low = MSEC_TO_SYSCLOCK(RETRY_DELAY_MS);
		if (iSetAlarm(&read_alarm, data_read_complete, &read_alarm) && !sceCdNop())
			sceCdSC(CD_STREAM_OFF, &drive_error);
		stream_retries = 1;
	}
	next_lsn += bank_sectors;
	return 0;
}

static void *disk_ready(u_int fno, void *buffer, int size)
{
	int mode = *(int *)buffer;
	int result;
	int unused;
	u_long bits;

	VERBOSE_KPRINTF(1, ("DISK READY call 0x%02x\n", CDVDreg_STATUS));
	switch (mode) {
	case CD_READY_WAIT:
		VERBOSE_KPRINTF(1, ("Wait Drive Ready %x\n", CDVDreg_READY));
		drive_event = sceCdSC(CD_SC_INTR_EVENT, &unused);
		while ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY
		    || sceCdSC(CD_SC_READ2_FLAG, &unused)) {
			VERBOSE_KPRINTF(2, ("Wait Drive Ready %x\n", CDVDreg_READY));
			DelayThread(READY_POLL_US);
			WaitEventFlag(drive_event, INTR_EF_NCMD_DONE, WEF_AND, &bits);
		}
		result = SCECdComplete;
		break;
	case CD_READY_REGISTER:
		ready_result[0] = CDVDreg_READY;
		return ready_result;
	default:
		if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY
		    && !sceCdSC(CD_SC_READ2_FLAG, &unused))
			result = SCECdComplete;
		else {
			VERBOSE_KPRINTF(1, ("Drive Not Ready\n"));
			result = SCECdNotReady;
		}
	}
	ready_result[0] = result;
	return ready_result;
}

/* The first word of the request is the EE's buffer for the TOC. */
static void get_toc(const struct cd_toc_arg *in, int size, struct cd_toc_reply *out)
{
	int result, intr_state, is_dvd;
	u_int dma_id;

	TRACE(("GET TOC call 0x%08x\n", in));
	result = sceCdGetToc(read_buffers[0]);
	TRACE(("GET TOC called\n"));
	toc_dma.data = (u_int)read_buffers[0];
	toc_dma.addr = (u_int)in->dest;
	toc_dma.size = DVD_TOC_BYTES;
	toc_dma.mode = 0;
	START_DMA(toc_dma, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	switch (CDVDreg_TYPE) {
	case SCECdPS2DVD:
	case SCECdDVDV:
		is_dvd = 1;
		break;
	case SCECdPS2CD:
	case SCECdPS2CDDA:
	case SCECdCDDA:
		is_dvd = 0;
		break;
	default:
		is_dvd = 0;
	}
	out->result = result;
	out->is_dvd = is_dvd;
}

static void get_disk_type(void *in, int size, u_char *out)
{
	int result = sceCdGetDiskType();

	memcpy(out, &result, sizeof(result));
}

static void get_drive_status(void *in, int size, u_char *out)
{
	int result = sceCdStatus();

	memcpy(out, &result, sizeof(result));
}

static void read_ilink(void *in, int size, struct cd_sreply *out)
{
	TRACE(("READ ILinkID call \n"));
	out->result = sceCdRI(out->data, &out->stat);
}

static void read_model(void *in, int size, struct cd_sreply *out)
{
	TRACE(("READ ILinkMN call \n"));
	out->result = sceCdRM((char *)out->data, &out->stat);
}

static void read_guid(void *in, int size, struct cd_id_reply *out)
{
	TRACE(("READ GUID call \n"));
	out->result = sceCdReadGUID(out->id);
}

static void read_model_id(void *in, int size, struct cd_id_reply *out)
{
	TRACE(("READ MODELID call \n"));
	out->result = sceCdReadModelID(out->id);
}

static void set_media_mode(const int *in, int size, struct cd_sreply *out)
{
	TRACE(("Media_Mode\n"));
	out->result = sceCdMmode(*in);
}

static void set_thread_priority(const int *in, int size, struct cd_sreply *out)
{
	TRACE(("Set Priority\n"));
	out->result = sceCdChangeThreadPriority(*in);
}

static void power_off(void *in, int size, struct cd_sreply *out)
{
	TRACE(("PowerOff\n"));
	out->result = sceCdPowerOff(&out->stat);
}

static void read_clock(void *in, int size, struct cd_clock_reply *out)
{
	TRACE(("READ RTC call \n"));
	out->result = sceCdReadClock(&out->clock);
}

/* Configuration replies start with the result and drive status words.
 * ReadConfig appends the requested blocks after them. */
static void open_config(const int *in, int size, union cd_rpc_reply *reply)
{
	struct cd_sreply *out = &reply->scmd;
	int *result = &out->result;
	int config, blocks, block, mode;

	TRACE(("OpenConfig call \n"));
	config = *in;
	mode = config & 0xff;
	block = (config >> 8) & 0xff;
	blocks = (config >> 16) & 0xff;
	*result = sceCdOpenConfig(block, mode, blocks, &out->stat);
	TRACE(("sceCdOpenConfig blk %d ret %d\n", blocks, *result));
}

static void close_config(void *in, int size, struct cd_sreply *out)
{
	int *result = &out->result;

	TRACE(("CloseConfig call \n"));
	*result = sceCdCloseConfig(&out->stat);
	TRACE(("readConfig ret %d : status %d\n", *result, out->stat));
}

static void read_config(void *in, int size, union cd_rpc_reply *reply)
{
	struct cd_sreply *out = &reply->scmd;
	int *result = &out->result;

	TRACE(("ReadConfig call \n"));
	*result = sceCdReadConfig(out->data, &out->stat);
	TRACE(("readConfig ret %d : status %d\n", *result, out->stat));
}

static void write_config(u_char *inbuf, int size, union cd_rpc_reply *reply)
{
	struct cd_sreply *out = &reply->scmd;
	int *result = &out->result;

	TRACE(("WriteConfig call \n"));
	*result = sceCdWriteConfig(inbuf, &out->stat);
	TRACE(("writeConfig ret %d : status %d\n", *result, out->stat));
}

static void apply_scmd(struct cd_scmd_arg *in, int size, u_char *out)
{
	u_char reply[SCMD_REPLY_SIZE];

	TRACE(("DEC SET call 0x%08x\n", in));
	sceCdApplySCmd(in->cmd, in->data, in->size, reply);
	memcpy(out, reply, sizeof(reply)); /* NOTE: bug: timeout leaves reply unset. */
}

static void apply_ncmd(struct cd_ncmd_arg *in, int size, u_char *out)
{
	int result = sceCdApplyNCmd(in->cmd, in->data, in->size);

	memcpy(out, &result, sizeof(result));
	sceCdSync(CD_SYNC_WAIT2);
}

static void get_drive_error(void *in, int size, struct cd_sreply *out)
{
	out->result = sceCdGetError();
}

static void tray_request(const int *in, int size, struct cd_sreply *out)
{
	TRACE(("Tray req call \n"));
	out->result = sceCdTrayReq(*in, &out->stat);
}

static void set_timeout(const struct cd_timeout_arg *in, int size, struct cd_sreply *out)
{
	TRACE(("Set Timeout from ee\n"));
	out->result = sceCdSetTimeout(in->selector, in->timeout_ms);
}

static int ncmd_ready(void)
{
	int unused;

	if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY
	    && !sceCdSC(CD_SC_READ2_FLAG, &unused) && sceCdSC(CD_SC_NOP, &unused))
		return SCECdComplete;
	TRACE(("Drive Not Ready\n"));
	return SCECdNotReady;
}

static void *ncmd_rpc(u_int fno, void *buffer, int size)
{
	int rpc_active = 1;

	ncmd_busy = 1;
	sceCdSC(CD_SC_EE_RPC, &rpc_active);
	switch (fno) {
	case CD_NCMD_READ: {
		struct cd_read_arg *request = buffer;

		if (CDVDreg_TYPE == SCECdPS2DVD) {
			if (request->mode.spindlctrl == SCECdSpinNom) {
				if (!sceCdSC(CD_SC_CD36KEY, &rpc_active)) {
					read_ee_checked(buffer, size, ncmd_result.bytes, RAW_DVD, CHECK_SECTOR_ID);
					break;
				}
				if (request->mode.spindlctrl == SCECdSpinNom) /* redundant as written */
					request->mode.spindlctrl = SCECdSpinStm;
			}
		} else {
			if (!sceCdSC(CD_SC_CD36KEY, &rpc_active)) {
				read_ee_checked(buffer, size, ncmd_result.bytes, RAW_CD, CHECK_SECTOR_ID);
				break;
			}
			if (request->mode.spindlctrl == SCECdSpinNom)
				request->mode.spindlctrl = SCECdSpinStm;
		}
		read_ee_direct(buffer, size, ncmd_result.bytes);
		break;
	}
	case CD_NCMD_READCHAIN:
		read_chain(buffer, size, &ncmd_result.result);
		break;
	case CD_NCMD_GETTOC:
		get_toc(buffer, size, &ncmd_result.toc);
		break;
	case CD_NCMD_SEEK:
		TRACE(("Call Seek lsn= %d\n", ((struct cd_read_arg *)buffer)->lsn));
		ncmd_result.result = sceCdSeek(((struct cd_read_arg *)buffer)->lsn);
		TRACE(("Call Seek end\n"));
		sceCdSync(CD_SYNC_TIMEOUT2);
		break;
	case CD_NCMD_STANDBY:
		TRACE(("Call Standby\n"));
		ncmd_result.result = sceCdStandby();
		sceCdSync(CD_SYNC_TIMEOUT_LONG);
		TRACE(("Call Standby called\n"));
		break;
	case CD_NCMD_STOP:
		TRACE(("Call Stop\n"));
		ncmd_result.result = sceCdStop();
		sceCdSync(CD_SYNC_TIMEOUT_LONG);
		break;
	case CD_NCMD_PAUSE:
		TRACE(("Call Pause\n"));
		ncmd_result.result = sceCdPause();
		sceCdSync(CD_SYNC_TIMEOUT2);
		break;
	case CD_NCMD_NCMD:
		apply_ncmd(buffer, size, ncmd_result.bytes);
		break;
	case CD_NCMD_READIOP:
		read_iop(buffer, size, &ncmd_result.result);
		break;
	case CD_NCMD_STREAM:
		stream_data(buffer, size, ncmd_result.bytes);
		break;
	case CD_NCMD_DISKREADY:
		ncmd_result.result = ncmd_ready();
		break;
	default:
		TRACE(("sce_cdvd no block IO :unrecognized code %x\n", fno));
		ncmd_result.result = 0;
	}
	rpc_active = 0;
	sceCdSC(CD_SC_EE_RPC, &rpc_active);
	ncmd_busy = 0;
	return &ncmd_result;
}

static void *scmd_rpc(u_int fno, void *buffer, int size)
{
	TRACE(("sce_cdvd S cmd start %d\n", fno));
	scmd_busy = 1;
	switch (fno) {
	case CD_SCMD_GETDISKTYPE:
		get_disk_type(buffer, size, scmd_result.bytes);
		break;
	case CD_SCMD_READCLOCK:
		read_clock(buffer, size, &scmd_result.rtc);
		break;
	case CD_SCMD_GETERROR:
		get_drive_error(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_TRAYREQ:
		tray_request(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_RI:
		read_ilink(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_RM:
		read_model(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_READ_GUID:
		read_guid(buffer, size, &scmd_result.machine);
		break;
	case CD_SCMD_READ_MODELID:
		read_model_id(buffer, size, &scmd_result.machine);
		break;
	case CD_SCMD_SCMD:
		apply_scmd(buffer, size, scmd_result.bytes);
		break;
	case CD_SCMD_STATUS:
		get_drive_status(buffer, size, scmd_result.bytes);
		break;
	case CD_SCMD_BREAK:
		rpc_break(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_MMODE:
		set_media_mode(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_PRIORITY:
		set_thread_priority(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_OPEN_CONFIG:
		open_config(buffer, size, &scmd_result);
		break;
	case CD_SCMD_CLOSE_CONFIG:
		close_config(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_READ_CONFIG:
		read_config(buffer, size, &scmd_result);
		break;
	case CD_SCMD_WRITE_CONFIG:
		write_config(buffer, size, &scmd_result);
		break;
	case CD_SCMD_POWEROFF:
		power_off(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_TIMEOUT:
		set_timeout(buffer, size, &scmd_result.scmd);
		break;
	default:
		TRACE(("sce_cdvd block IO :unrecognized code 0x%02x\n", fno));
		scmd_result.scmd.result = 0;
	}
	TRACE(("sce_cdvd S cmd end\n"));
	scmd_busy = 0;
	return &scmd_result;
}

static void power_loop(void)
{
	sceSifCmdHdr packet;
	int unused;
	u_long bits;
	u_int dma_id;

	drive_event = sceCdSC(CD_SC_INTR_EVENT, &unused);
	for (;;) {
		ClearEventFlag(drive_event, ~INTR_EF_FSV_POWEROFF);
		WaitEventFlag(drive_event, INTR_EF_FSV_POWEROFF, WEF_AND, &bits);
		if (unloading)
			break;
		if (!suppress_power) {
			dma_id = sceSifSendCmd(CD_POFF_CMD, &packet, sizeof(packet), NULL, NULL, 0);
			while (sceSifDmaStat(dma_id) >= 0)
				;
		}
	}
}

static int control_thread(void *arg)
{
	sceSifSetRpcQueue(&control_queue, GetThreadId());
	sceSifRegisterRpc(&init_server, CD_SERVER_INIT, init_rpc, init_buffer, NULL, NULL, &control_queue);
	sceSifRegisterRpc(&ready_server, CD_SERVER_DISKREADY, disk_ready, ready_buffer, NULL, NULL, &control_queue);
	sceSifRegisterRpc(&scmd_server, CD_SERVER_SCMD, scmd_rpc, scmd_buffer, NULL, NULL, &control_queue);
	sceSifRpcLoop(&control_queue);
	ExitDeleteThread();
	return 0;
}

static int command_thread(void *arg)
{
	sceSifSetRpcQueue(&command_queue, GetThreadId());
	sceSifRegisterRpc(&search_server, CD_SERVER_SEARCH, search_rpc, &search_buffer, NULL, NULL, &command_queue);
	sceSifRegisterRpc(&ncmd_server, CD_SERVER_NCMD, ncmd_rpc, ncmd_buffer, NULL, NULL, &command_queue);
	sceSifRpcLoop(&command_queue);
	ExitDeleteThread();
	return 0;
}
