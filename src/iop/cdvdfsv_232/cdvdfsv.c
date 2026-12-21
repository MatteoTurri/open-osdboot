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
#include <cdvdman_232.h>
#include <ioman.h>
#include <dmacman.h>

static char __ps2_libinfo__[16] = "PsIIcdvdfsv 2349"; /* unused, but part of the layout */
ModuleInfo Module = { "cdvd_ee_driver", 0x0220 };
extern struct _iop_library _exp_cdvdfsv;

#include <cdvdreg.h>

enum {
	MAIN_THREAD,
	CONTROL_THREAD,
	COMMAND_THREAD,
	READY_THREAD,
	THREAD_COUNT
};

#define DEFAULT_PRIORITY    81
#define PRIORITY_OPTION     "thpri="
#define MAIN_STACK_SIZE     0x800
#define RPC_STACK_SIZE      0x1900
#define CD_RPC_SEARCH       0xff    /* function number reported to CDVDMAN during a search */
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
static u_char *stream_buffer = NULL;
static int suppress_power = 0;
static int unloading = 0;
static int ncmd_busy = 0;
static int scmd_busy = 0;

#define MODLOAD_REMOVABLE   0x0104  /* the first MODLOAD that can unload a module */
static libcaller modload = { 0, NULL, 0x0100, 0, { "modload" } };
static int batch_retry_distance = 0;    /* chunks from the requested LSN */
static int batch_retry_pass = 0;
static int retry_distance = 0;          /* the same for the reads of the edges */
static int retry_pass = 0;
static int drive_error = 0;
static u_int bank_sector = 0;
static u_char *current_sector = NULL;
static void *status_addr = NULL;
static int error_count = 0;
static u_int stream_retries = 0;

u_char *read_buffers[2];
u_char *toc_read_buffer;
u_int stream_unused;        /* unused, but part of the layout */

static sceSifDmaData toc_dma;
static SysClock read_alarm;
static int stream_status;
static int drive_event;
static int scmd_event;
static int threads[THREAD_COUNT];
static volatile cdvdman_internal *drive;
static struct cd_init_reply init_result;
static struct cd_rdata edges;
static sceSifQueueData command_queue, control_queue, ready_queue;
static sceSifServeData init_server, search_server, ncmd_server, ready_server, ready_server2, scmd_server;
static int search_result[4];
static u_int read_position;
static int read_error;
/* The drive callback fills write_bank while the RPC thread drains read_bank. */
static volatile u_char bank_full[MAX_BANKS];
static volatile u_int next_lsn;
static volatile int write_bank;
static volatile int read_bank;
static volatile int read_offset;
static volatile sceCdRMode read_mode;
static int starting;
static int stream_error;
static int audio_sector_size;
static int ready_result[4];
static union cd_ncmd_reply ncmd_result;
static union cd_rpc_reply scmd_result;
static int scmd_buffer[260];
static int ncmd_buffer[256];
static int init_buffer[4];
static struct cd_layer_search search_buffer;
static int ready_buffer[4];
u_char extra_buffer[(CHUNK_SECTORS + 1) * CDDA_SUBQ_BYTES];

static int init_servers(void);
static int main_thread(void *arg);
static void parse_args(int argc, char **argv);
static void power_loop(void);
static int ready_thread(void *arg);
static int control_thread(void *arg);
static int command_thread(void *arg);

static int remove_servers(void)
{
	int i;

	sceSifRemoveRpc(&init_server, &control_queue);
	sceSifRemoveRpc(&ready_server, &control_queue);
	sceSifRemoveRpc(&scmd_server, &control_queue);
	sceSifRemoveRpc(&ready_server2, &ready_queue);
	sceSifRemoveRpc(&search_server, &command_queue);
	sceSifRemoveRpc(&ncmd_server, &command_queue);
	sceSifRemoveRpcQueue(&control_queue);
	sceSifRemoveRpcQueue(&command_queue);
	sceSifRemoveRpcQueue(&ready_queue);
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
	int removable;
	void *entries;

	if (argc >= 0) {
		if (RegisterLibraryEntries(&_exp_cdvdfsv))
			return NO_RESIDENT_END;
		read_buffers[0] = sceGetFsvRbuf();
		read_buffers[1] = extra_buffer;
		toc_read_buffer = read_buffers[0];
		parse_args(argc, argv);
		init_servers();
		removable = 0;
		CpuSuspendIntr(&state);
		entries = QueryLibraryEntryTable(&modload);
		if (entries) {
			struct _iop_library *lib = (struct _iop_library *)entries - 1;

			removable = lib->version >= MODLOAD_REMOVABLE;
		}
		CpuResumeIntr(state);
		if (removable)
			return REMOVABLE_RESIDENT_END;
		Kprintf("Warning cdvdfsv.irx: Unload function can't be used.\n");
		return RESIDENT_END;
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
	int unused;

	boot = QueryBootMode(BOOT_MODE_ILOADP);
	if (boot && (boot->data[0] & ILOADP_NO_FILEIO)) {
		printf(" No cdvd driver \n");
		return 1;
	}
	sceCdSC(CD_SC_STATE_ADDR, (int *)&drive);
	scmd_event = sceCdSC(CD_SC_SCMD_EVENT, &unused);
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
	struct ThreadParam worker, control;
	int control_id, worker_id;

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
	worker.attr = TH_C;
	worker.entry = (void (*)())command_thread;
	worker.stackSize = RPC_STACK_SIZE;
	worker.option = 0;
	worker.initPriority = priority;
	worker_id = CreateThread(&worker);
	StartThread(worker_id, 0);
	threads[COMMAND_THREAD] = worker_id;
	worker.attr = TH_C;
	worker.entry = (void (*)())ready_thread;
	worker.stackSize = MAIN_STACK_SIZE;
	worker.option = 0;
	worker.initPriority = priority;
	worker_id = CreateThread(&worker);
	StartThread(worker_id, 0);
	threads[READY_THREAD] = worker_id;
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
	ChangeThreadPriority(threads[READY_THREAD], value);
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
        if (!(id))                                        \
            DelayThread(DMA_RETRY_US);                    \
    } while (!(id))

static void *search_rpc(u_int fno, void *buffer, int size)
{
	static sceSifDmaData search_dma;
	struct cd_search *request = buffer;
	int result, state;
	int rpc = CD_RPC_SEARCH;
	u_int id;

	sceCdSC(CD_SC_EE_RPC, &rpc);
	TRACE(("search file name %s call struct_siz %d\n", request->name, size));
	if (size == sizeof(struct cd_layer_search)) {
		result = sceCdLayerSearchFile(&request->file, request->name, ((struct cd_layer_search *)buffer)->layer);
		search_dma.data = (u_int)request;
		search_dma.addr = (u_int)request->dest;
		search_dma.size = sizeof(request->file);
	} else if (size == sizeof(*request)) {
		printf("sceCdSearchFile: Called from Not_Dual_layer Version.\n");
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
	START_DMA(search_dma, id, state);
	rpc = 0;
	sceCdSC(CD_SC_EE_RPC, &rpc);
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

static void read_iop(union cd_read_request *buffer, int size, int *out)
{
	static sceSifDmaData progress_dma;
	struct cd_read_arg *request;
	int error, intr_state, result;
	u_int dma_id;

	request = &buffer->read;
	read_error = SCECdErREADCFR;
	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &error));
	SET_DMA(progress_dma, &read_position, request->progress, sizeof(read_position));

	TRACE(("sceCdReadIOPm addr= 0x%08x sector= %d\n", request->buffer, request->sectors));
	result = sceCdRE(request->lsn, request->sectors, request->buffer, &request->mode);
	while (sceCdSync(CD_SYNC_CHECK)) {
		read_position = sceCdGetReadPos();
		START_DMA(progress_dma, dma_id, intr_state);
		DelayThread(READ_PROGRESS_US);
		while (sceSifDmaStat(dma_id) >= 0)
			;
	}
	error = sceCdGetError();
	if (error || !result) {
		if (!result)
			sceCdSC(CD_SC_SET_ERROR, &read_error);
		TRACE(("Read error code %x cmd error %d\n", error, result));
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

static u_char decode_sector_byte(int decode_enabled, int key, int shift, u_char data)
{
	if (!decode_enabled)
		return data;
	shift %= 8;
	return ((data << shift) | ((u_int)data >> (8 - shift))) ^ key;
}

static int read_dma_complete(cdvdman_internal *state)
{
	iSetEventFlag(drive_event, INTR_EF_DMA_DONE);
	return 0;
}

static int check_sector_ids(u_int lsn, u_int sectors, int is_dvd, const u_char *data, int decode_enabled, int shift)
{
	sceCdlLOCCD pos;
	int unused, key;
	u_int i, sector_lsn;
	int dvd_layer = 0;

	if (decode_enabled)
		key = sceCdSC(CD_SC_DECODE_KEY, &unused); /* NOTE: bug: 2.32 sets stream_flag to -24 and returns it. */
	else
		key = 0;
	for (i = 0; i < sectors; i++) {
		if (!is_dvd) {
			pos.minute = decode_sector_byte(decode_enabled, key, shift, data[i * CD_RAW_BYTES]);
			pos.second = decode_sector_byte(decode_enabled, key, shift, data[i * CD_RAW_BYTES + 1]);
			pos.sector = decode_sector_byte(decode_enabled, key, shift, data[i * CD_RAW_BYTES + 2]);
			sector_lsn = sceCdPosToInt(&pos);
		} else {
			sector_lsn = decode_sector_byte(decode_enabled, key, shift, data[i * DVD_RAW_BYTES + 3]);
			sector_lsn += decode_sector_byte(decode_enabled, key, shift, data[i * DVD_RAW_BYTES + 2]) << 8;
			sector_lsn += decode_sector_byte(decode_enabled, key, shift, data[i * DVD_RAW_BYTES + 1]) << 16;
			dvd_layer = decode_sector_byte(decode_enabled, key, shift, data[i * DVD_RAW_BYTES]) & 1;
			sector_lsn -= DVD_PSN_BASE;

			if (drive->opo_or_para != DVD_SINGLE_LAYER /* redundant as written */
			    && lsn + i >= drive->layer_1_lsn && drive->opo_or_para == DVD_PARALLEL_TRACK)
				sector_lsn += drive->layer_1_lsn;
		}
		if (sector_lsn != lsn + i) {
			TRACE(("Read_EE Sector_ID error lsn= %d readlsn= %d layer= %d layer1_start %d\n", lsn + i,
			    sector_lsn, dvd_layer, drive->layer_1_lsn));
			return 0;
		}
	}
	return 1;
}

#define DMA_SECTORS         8

/* The drive fills one batch at a time. Two extra raw sectors before the
 * batch hold the previous sector and the start of the packed DMA buffer. */
static int read_ee_batches(u_int lsn, u_int sectors, sceCdRMode *mode, int is_dvd, int check_sector_id,
    int decode_enabled, int shift, u_char *dest, u_int sector_offset, u_int sector_size, u_int dma_bytes,
    sceSifDmaData *progress)
{
	static sceSifDmaData transfer, sector_dma[CHUNK_SECTORS + 1];
	u_int raw_bytes[2] = { CD_RAW_BYTES, DVD_RAW_BYTES };
	int error, state, channel_state;
	u_char *ee_dest;
	u_int read_lsn, bytes_remaining, sectors_done, dma_id;
	int batch_count, failed, retry;
	u_char *packed_buffer, *saved_sector, *raw_data, *src, *dst;
	int part; /* entry in the DMA list, or bytes of the last partial sector */
	int copied; /* bytes of the first sector, then whole sectors copied */
	int batch_sectors, batch_index, is_last_batch, result;

	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &error));
	saved_sector = toc_read_buffer;
	packed_buffer = saved_sector + CD_RAW_BYTES;
	raw_data = packed_buffer + CD_RAW_BYTES;
	read_error = SCECdErREADCF;
	batch_retry_distance = 0;
	batch_retry_pass = 0;
	batch_sectors = DMA_SECTORS; /* NOTE: bug: a retry inherits the final batch size. */
	if (sectors <= DMA_SECTORS)
		batch_sectors = sectors;
	batch_count = sectors / DMA_SECTORS;
	if (sectors % DMA_SECTORS)
		batch_count++;
	if (sector_size != CD_RAW_BYTES && !sector_offset) {
		for (batch_index = 0; batch_index < DMA_SECTORS; batch_index++) {
			sector_dma[batch_index].mode = 0;
			sector_dma[batch_index].size = sector_size;
		}
	}

	for (;;) {
		retry = 0;
		ee_dest = dest;
		bytes_remaining = dma_bytes;
		drive->dec_mode_set = 1;
		drive->dec_mode_last_set = 0;
		CpuSuspendIntr(&state);
		if (decode_enabled) {
			drive->dec_shift = shift;
			drive->dec_state = CD_DECODE_ONCE;
		}
		if (lsn < ID_RETRY_STEPS * CHUNK_SECTORS)
			read_lsn = lsn + CHUNK_SECTORS * batch_retry_distance;
		else
			read_lsn = lsn - CHUNK_SECTORS * batch_retry_distance;
		if (!is_dvd)
			result = sceCdRead0(read_lsn, sectors, raw_data, mode, batch_sectors, read_dma_complete);
		else
			result = sceCdRV(read_lsn, sectors, raw_data, mode, batch_sectors, read_dma_complete);
		CpuResumeIntr(state);
		if (!result) {
			drive->dec_state = CD_DECODE_OFF;
			drive->dec_mode_set = 0;
			sceCdSC(CD_SC_SET_ERROR, &read_error);
			return 0;
		}
		SetAlarm(&read_alarm, read_timeout, &read_alarm);
		sectors_done = 0;
		failed = 0;
		/* Drain the remaining batches after a read error. A wrong sector ID
         * stops transfers to the EE only when check_sector_id is set. */
		for (batch_index = 0; batch_index < batch_count; batch_index++) {
			do {
				is_last_batch = batch_index == batch_count - 1;
				sceCdSync(CD_SYNC_DMA);
				if (drive->dec_mode_last_set)
					goto complete;
				if (!sceCdGetError())
					break;
				failed = 1;
				goto next_batch;
			} while (0);

			if (!check_sector_ids(lsn + sectors_done, batch_sectors, is_dvd, raw_data, decode_enabled,
			        shift)
			    && check_sector_id) {
				retry = 1;
				failed = 1;
			}
			if (!failed && !batch_retry_distance) {
				if (sector_size == CD_RAW_BYTES && !is_dvd) {
					if (sector_offset) {
						if (!batch_index) {
							optimized_memcpy(saved_sector,
							    raw_data + (batch_sectors - 1) * CD_RAW_BYTES,
							    CD_RAW_BYTES);
							transfer.size = !is_last_batch
							    ? (batch_sectors - 1) * sector_size
							    : bytes_remaining;
							optimized_memcpy(packed_buffer, raw_data + sector_offset,
							    transfer.size);
						} else {
							optimized_memcpy(packed_buffer, saved_sector + sector_offset,
							    sector_size - sector_offset);
							optimized_memcpy(saved_sector,
							    raw_data + (batch_sectors - 1) * CD_RAW_BYTES,
							    CD_RAW_BYTES);
							transfer.size = !is_last_batch
							    ? (batch_sectors - 1) * sector_size + sector_offset
							    : bytes_remaining;
							optimized_memcpy(packed_buffer + (sector_size - sector_offset),
							    raw_data, transfer.size);
						}
						transfer.data = (u_int)packed_buffer;
					} else {
						transfer.data = (u_int)raw_data;
						transfer.size = batch_sectors
						    * sector_size; /* NOTE: bug: includes tail bytes sent separately. */
					}
					transfer.addr = (u_int)ee_dest;
					transfer.mode = 0;
					ee_dest += transfer.size;
					bytes_remaining -= transfer.size;
					START_DMA(transfer, dma_id, state);
				} else if (!sector_offset) {
					for (part = 0; part < batch_sectors; part++) {
						sector_dma[part].data =
						    (u_int)(raw_data + (part * raw_bytes[is_dvd] + CD_HEADER_BYTES));
						sector_dma[part].addr =
						    (u_int)(dest + sectors_done * sector_size + part * sector_size);
					}
					do {
						CpuSuspendIntr(&state);
						dma_id = sceSifSetDma(sector_dma, batch_sectors);
						CpuResumeIntr(state);
						if (!dma_id)
							DelayThread(DMA_RETRY_US);
					} while (!dma_id);
				} else {
					part = sector_size;
					if (!is_last_batch)
						part = sector_offset;

					if (!batch_index) {
						optimized_memcpy(saved_sector,
						    raw_data + (batch_sectors - 1) * raw_bytes[is_dvd],
						    raw_bytes[is_dvd]);
						copied = sector_size - sector_offset;
						optimized_memcpy(packed_buffer,
						    raw_data + (sector_offset + CD_HEADER_BYTES), copied);
						dst = packed_buffer + copied;
						src = raw_data + (raw_bytes[is_dvd] + CD_HEADER_BYTES);
						for (copied = 0; copied < batch_sectors - 2; copied++) {
							optimized_memcpy(dst, src, sector_size);
							src += raw_bytes[is_dvd];
							dst += sector_size;
						}
						optimized_memcpy(dst, src, part);
						transfer.size = !is_last_batch ? sector_size * (batch_sectors - 1)
						                               : bytes_remaining;
					} else {
						copied = sector_size - sector_offset;
						optimized_memcpy(packed_buffer,
						    saved_sector + (sector_offset + CD_HEADER_BYTES), copied);
						optimized_memcpy(saved_sector,
						    raw_data + (batch_sectors - 1) * raw_bytes[is_dvd],
						    raw_bytes[is_dvd]);
						dst = packed_buffer + copied;
						src = raw_data + CD_HEADER_BYTES;
						for (copied = 0; copied < batch_sectors - 1; copied++) {
							optimized_memcpy(dst, src, sector_size);
							src += raw_bytes[is_dvd];
							dst += sector_size;
						}
						optimized_memcpy(dst, src, part);
						transfer.size =
						    !is_last_batch ? sector_size * batch_sectors : bytes_remaining;
					}
					transfer.data = (u_int)packed_buffer;
					transfer.addr = (u_int)ee_dest;
					transfer.mode = 0;
					ee_dest += transfer.size;
					bytes_remaining -= transfer.size;
					START_DMA(transfer, dma_id, state);
				}
				while (sceSifDmaStat(dma_id) >= 0)
					;
			}
next_batch:
			CpuSuspendIntr(&state);
			if (is_last_batch) {
				DisableIntr(INUM_DMA_3, &channel_state);
			} else {
				sectors_done += batch_sectors;
				batch_sectors = DMA_SECTORS;
				if (sectors < sectors_done + batch_sectors)
					batch_sectors = sectors - sectors_done;
				ClearEventFlag(drive_event, ~INTR_EF_DMA_DONE);
				dmac_ch_set_chcr(IOP_DMAC_CDVD, 0);
				channel_state = dmac_ch_get_chcr(IOP_DMAC_CDVD);
				drive->dma3_param.maddress = raw_data;
				dmac_ch_set_madr(IOP_DMAC_CDVD, (u_int)raw_data);
				dmac_ch_set_bcr(IOP_DMAC_CDVD,
				    ((drive->dma3_param.blkcount * batch_sectors) << 16) | drive->dma3_param.blkwords);
				dmac_ch_set_chcr(IOP_DMAC_CDVD, CDVD_DMA_CHCR_START);
				channel_state = dmac_ch_get_chcr(IOP_DMAC_CDVD);
				if (progress) {
					read_position +=
					    sector_size * batch_sectors; /* NOTE: bug: counts the next batch. */
					sceSifSetDma(progress, 1);
				}
			}
			CpuResumeIntr(state);
		}
complete:
		sceCdSync(CD_SYNC_NCMD);
		CancelAlarm(read_timeout, &read_alarm);
		drive->dec_mode_set = 0;
		drive->dec_state = CD_DECODE_OFF;
		error = sceCdGetError();
		if (drive->dec_mode_last_set) {
			retry = 1;
			error = 0;
			mode->spindlctrl = CD_RETRY_SPIN;
		}
		if (error || batch_retry_pass >= MAX_RETRIES) {
			if (batch_retry_pass >= MAX_RETRIES && !error)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			return 0;
		}
		if (!retry)
			return 1;
		if (!batch_retry_distance) {
			batch_retry_pass++;
			TRACE(("Read_CD/DVD-ROM Error Recover Start\n"));
			batch_retry_distance = ID_RETRY_STEPS;
		}
		batch_retry_distance--;
	}
}

static int read_raw_sectors(u_int lsn, u_int sectors, u_char *data, sceCdRMode *mode, int is_dvd, int check_sector_id,
    int decode_enabled, int shift)
{
	int error, state, result;
	u_int read_lsn;

	read_alarm.hi = 0;
	read_alarm.low = MSEC_TO_SYSCLOCK(sceCdSC(CD_SC_SYNC_TIMEOUT, &error));
	read_error = SCECdErREADCF;
	retry_distance = 0;
	retry_pass = 0;
	for (;;) {
		CpuSuspendIntr(&state);
		if (decode_enabled) {
			drive->dec_shift = shift;
			drive->dec_state = CD_DECODE_ONCE;
		}
		if (lsn < ID_RETRY_STEPS * CHUNK_SECTORS)
			read_lsn = lsn + CHUNK_SECTORS * retry_distance;
		else
			read_lsn = lsn - CHUNK_SECTORS * retry_distance;
		if (!is_dvd)
			result = sceCdRead0(read_lsn, sectors, data, mode, 0, NULL);
		else
			result = sceCdRV(read_lsn, sectors, data, mode, 0, NULL);
		CpuResumeIntr(state);
		if (result)
			SetAlarm(&read_alarm, read_timeout, &read_alarm);
		sceCdSync(CD_SYNC_NCMD);
		CancelAlarm(read_timeout, &read_alarm);
		drive->dec_state = CD_DECODE_OFF;
		error = sceCdGetError();
		if (error || !result || retry_pass >= MAX_RETRIES) {
			VERBOSE_KPRINTF(1, ("Read error error code %x cmd error %d\n", error, result));
			if ((!result || retry_pass >= MAX_RETRIES) && !error)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			return 0;
		}
		if (check_sector_ids(lsn, sectors, is_dvd, data, decode_enabled, shift) || !check_sector_id)
			return 1;
		if (!retry_distance) {
			retry_pass++;
			TRACE(("Read_CD/DVD-ROM Sector_ID Error Recover Start\n"));
			retry_distance = ID_RETRY_STEPS;
		}
		retry_distance--;
	}
}

#define READ_SECTORS        64

static void read_ee_checked(union cd_read_request *buffer, int size, u_char *out, int is_dvd, int check_sector_id,
    int decode_enabled)
{
	static sceCdRMode raw_mode;
	static sceSifDmaData checked_dma, checked_progress;
	int unused, intr_state;
	u_int byte_offset, head_bytes, tail_bytes;
	u_int dest_addr;
	u_char *head_addr, *ee_dest, *tail_addr;
	int requested_pattern;
	u_int lsn, end_lsn, sectors, sector_size;
	u_char *dest, *src, *dst;
	u_int total_bytes, bytes_left, sector_offset;
	u_int chunk_lsn, sector_count;
	u_int chunk_bytes, dma_bytes, dma_id = 0;
	int shift = 0;
	u_int raw_bytes[2] = { CD_RAW_BYTES, DVD_RAW_BYTES };
	struct cd_read_arg *request;
	u_int i, raw_offset, copied;

	request = &buffer->read;
	dest = request->buffer;
	sectors = request->sectors;
	lsn = request->lsn;
	memcpy(&raw_mode, &request->mode, sizeof(raw_mode));
	if (decode_enabled)
		shift = buffer->decoded.shift;
	SET_DMA(checked_progress, &read_position, request->progress, sizeof(read_position));
	if (!is_dvd) {
		requested_pattern = raw_mode.datapattern;
		SECTOR_BYTES(requested_pattern, sector_size);
		raw_mode.datapattern = SCECdSecS2340;
	} else {
		if (!sceCdSC(CD_SC_CHECK_DUAL, &unused)) {
			read_error = SCECdErREADCFR;
			sceCdSC(CD_SC_SET_ERROR, &read_error);
			tail_bytes = head_bytes = bytes_left = 0;
			head_addr = tail_addr = NULL;
			goto finish; /* NOTE: bug: finish sends an unset byte_offset. */
		}
		lsn = request->lsn = sceCdSC(CD_SC_DUAL_LSN, (int *)&lsn);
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
	VERBOSE_KPRINTF(1, ("CD/DVD-ROM lsn= %d sec= %d\n", lsn, sectors));
	VERBOSE_KPRINTF(1, ("f psize= %d bsize= %d ssize= %d\n", head_bytes, bytes_left, tail_bytes));

	/* Split off the partial cache lines for the EE to copy from edges.
     * The middle is passed to read_ee_batches for DMA. */
	if (head_bytes) {
		sector_count = 2;
		if (lsn + byte_offset / sector_size + sector_count > end_lsn)
			sector_count = 1;
		TRACE(("0 CD_READ LBN= %d sectors= %d all= %d\n", lsn + byte_offset / sector_size, sector_count,
		    sectors));
		if (!read_raw_sectors(lsn + byte_offset / sector_size, sector_count, toc_read_buffer, &raw_mode, is_dvd,
		        check_sector_id, decode_enabled, shift)) {
			head_bytes = 0;
			bytes_left = 0;
			goto finish;
		}
		raw_offset = CD_HEADER_BYTES;
		if (requested_pattern == SCECdSecS2340 && !is_dvd) {
			for (i = 0; i < head_bytes; i++)
				edges.head[i] = toc_read_buffer[i];
		} else {
			for (i = 0; i < head_bytes; i++) {
				if (i && !(i % sector_size))
					raw_offset += raw_bytes[is_dvd] - sector_size;
				edges.head[i] = toc_read_buffer[raw_offset++];
			}
		}
		byte_offset += head_bytes;
	}

	while (bytes_left) {
		if (spin_control != -1)
			raw_mode.spindlctrl = spin_control;
		sector_offset = byte_offset % sector_size;
		chunk_lsn = lsn + byte_offset / sector_size;
		if (bytes_left > READ_SECTORS * sector_size) {
			if (chunk_lsn % CHUNK_SECTORS) {
				sector_count = CHUNK_SECTORS - chunk_lsn % CHUNK_SECTORS;
				chunk_bytes = sector_size * sector_count;
				dma_bytes = chunk_bytes;
				if (sector_offset)
					sector_count++;
			} else {
				sector_count = READ_SECTORS;
				chunk_bytes = READ_SECTORS * sector_size;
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
		read_position = byte_offset;
		if (!read_ee_batches(chunk_lsn, sector_count, &raw_mode, is_dvd, check_sector_id, decode_enabled, shift,
		        ee_dest, sector_offset, sector_size, dma_bytes, &checked_progress)) {
			bytes_left = 0;
			goto finish;
		}
		while (sceSifDmaStat(dma_id) >= 0)
			;
		CpuSuspendIntr(&intr_state);
		dma_id = sceSifSetDma(&checked_progress, 1);
		CpuResumeIntr(intr_state);
		ee_dest += dma_bytes;
		bytes_left -= chunk_bytes;
		byte_offset += chunk_bytes;
	}

	if (tail_bytes) {
		sector_count = 2;
		sector_offset = byte_offset % sector_size;
		if (lsn + byte_offset / sector_size + sector_count > end_lsn)
			sector_count = 1;
		TRACE(("2 CD_READ LBN= %d sectors= %d\n", lsn + byte_offset / sector_size, sector_count));
		if (!read_raw_sectors(lsn + byte_offset / sector_size, sector_count, toc_read_buffer, &raw_mode, is_dvd,
		        check_sector_id, decode_enabled, shift)) {
			bytes_left = 0;
			goto finish;
		}
		if (requested_pattern == SCECdSecS2340 && !is_dvd) {
			for (i = 0; i < tail_bytes; i++)
				edges.tail[i] = toc_read_buffer[sector_offset + i];
		} else if (!sector_offset) {
			raw_offset = CD_HEADER_BYTES;
			for (i = 0; i < tail_bytes; i++) {
				if (i && !(i % sector_size))
					raw_offset += raw_bytes[is_dvd] - sector_size;
				edges.tail[i] = toc_read_buffer[raw_offset++];
			}
		} else {
			copied = sector_size - sector_offset;
			dst = edges.tail;
			src = toc_read_buffer + (sector_offset + CD_HEADER_BYTES);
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
	TRACE(("b psize= %d paddr= %08x bsize= %d ssize= %d saddr %08x\n", head_bytes, head_addr, bytes_left,
	    tail_bytes, tail_addr));
	while (sceSifDmaStat(dma_id) >= 0)
		;
	read_position = byte_offset;
	SET_DMA(checked_dma, &edges, request->edges, sizeof(edges));
	do {
		CpuSuspendIntr(&intr_state);
		dma_id = sceSifSetDma(&checked_dma, 1);
		sceSifSetDma(&checked_progress, 1);
		CpuResumeIntr(intr_state);
		if (!dma_id)
			DelayThread(DMA_RETRY_US);
	} while (!dma_id);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	spin_control = -1;
	TRACE(("read end\n"));
	memcpy(out, &byte_offset, sizeof(byte_offset));
}

static int read_chain_entry_ee(u_int lsn, u_int sectors, u_char *dest, sceCdRMode *mode, int is_dvd,
    int check_sector_id)
{
	sceCdRMode raw;
	int unused;
	int success = 1; /* NOTE: bug: even a failed chain entry reports success. */
	u_int sector_size, bytes_left, byte_offset;
	u_int chunk_lsn, chunk_bytes, sector_count, dma_bytes;

	memcpy(&raw, mode, sizeof(raw));
	if (!is_dvd) {
		SECTOR_BYTES(raw.datapattern, sector_size);
		raw.datapattern = SCECdSecS2340;
	} else {
		if (!sceCdSC(CD_SC_CHECK_DUAL, &unused)) {
			read_error = SCECdErREADCFR;
			sceCdSC(CD_SC_SET_ERROR, &read_error);
			goto finish;
		}
		lsn = sceCdSC(CD_SC_DUAL_LSN, (int *)&lsn);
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
		if (!read_ee_batches(chunk_lsn, sector_count, &raw, is_dvd, check_sector_id, 0, 0, dest, 0, sector_size,
		        dma_bytes, NULL))
			break;
		dest += dma_bytes;
		bytes_left -= chunk_bytes;
		byte_offset += chunk_bytes;
	}
finish:
	return success;
}

static void read_chain(union cd_read_request *buffer, int size, int *out)
{
	static sceSifDmaData chain_progress;
	int is_dvd;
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
			result = sceCdRE(lsn, sectors, (void *)addr, mode);
			if (result == 1) {
				sceCdSync(CD_SYNC_WAIT);
				result = !sceCdGetError();
			} else {
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			}
		} else {
			TRACE(("ReadChain EE  Memory addr= 0x%08x sector= %d\n", lsn, sectors));
			is_dvd = CDVDreg_TYPE == SCECdPS2DVD;
			result = read_chain_entry_ee(lsn, sectors, (void *)addr, mode, is_dvd,
			    !sceCdSC(CD_SC_CD36KEY, &unused));
		}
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

/* While the drive fills one bank, send the previous bank to the EE.
 * End-of-media and format errors are reported after the final transfer. */
static void read_cdda(union cd_read_request *buffer, int size, u_char *out, int full_read)
{
	static sceSifDmaData data_dma;
	int intr_state, saved_error = 0;
	u_int byte_offset, head_bytes, tail_bytes, chunk_bytes;
	u_char *head_addr, *tail_addr;
	struct cd_read_arg *request;
	sceCdRMode *mode;
	u_char *dest, *ee_dest;
	u_int sector_size, sectors, total_bytes, dest_addr, bytes_left, sector_offset, sector_count;
	u_int i, dma_id, pending_bytes;
	int dma_bank, error, result, fill_bank, dma_pending;

	request = &buffer->read;
	mode = &request->mode;
	dest = request->buffer;
	read_error = SCECdErREADCFR;
	sectors = request->sectors;
	switch (mode->datapattern) {
	case SCECdSecS2352:
		sector_size = CDDA_BYTES;
		break;
	case SCECdSecS2368:
		sector_size = CDDA_SUBQ_BYTES;
		break;
	default:
		sector_size = CDDA_BYTES; /* NOTE: bug: 2448-byte sectors can overrun extra_buffer. */
		break;
	}
	total_bytes = sector_size * sectors;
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
		TRACE(
		    ("0 CD_READ LBN= %d sectors= %d all= %d\n", request->lsn + byte_offset / sector_size, 2, sectors));
		if (!full_read)
			result = sceCdReadCDDA(request->lsn + byte_offset / sector_size, 2, read_buffers[0], mode);
		else
			result = sceCdReadFull(request->lsn + byte_offset / sector_size, 2, read_buffers[0], mode);
		sceCdSync(CD_SYNC_TIMEOUT);
		error = sceCdGetError();
		if (error || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			TRACE(("Read error code %x cmd error %d\n", error, result));
			if (error == SCECdErEOM || error == SCECdErSFRMTNG)
				saved_error = error;
			else {
				head_bytes = 0;
				goto finish;
			}
		}
		for (i = 0; i < head_bytes; i++)
			edges.head[i] = read_buffers[0][i];
		byte_offset += head_bytes;
	}

	pending_bytes = dma_pending = fill_bank = 0;
	while (bytes_left) {
		chunk_bytes = bytes_left > CHUNK_SECTORS * sector_size ? CHUNK_SECTORS * sector_size : bytes_left;
		sector_offset = byte_offset % sector_size;
		sector_count = CHUNK_SECTORS; /* NOTE: bug: even a short final chunk reads 16 or 17 sectors. */
		if (sector_offset)
			sector_count++;
		if (!full_read)
			result = sceCdReadCDDA(request->lsn + byte_offset / sector_size, sector_count,
			    read_buffers[fill_bank], mode);
		else
			result = sceCdReadFull(request->lsn + byte_offset / sector_size, sector_count,
			    read_buffers[fill_bank], mode);
		if (dma_pending) {
			dma_bank = fill_bank ^ 1;
			if (sector_offset)
				optimized_memcpy(read_buffers[dma_bank], read_buffers[dma_bank] + sector_offset,
				    pending_bytes);
			SET_DMA(data_dma, read_buffers[dma_bank], ee_dest, pending_bytes);
			START_DMA(data_dma, dma_id, intr_state);
			ee_dest += pending_bytes;
		}
		/* Finish the previous DMA before reusing its buffer. */
		if (dma_pending) {
			while (sceSifDmaStat(dma_id) >= 0)
				;
		}
		sceCdSync(CD_SYNC_TIMEOUT);
		error = sceCdGetError();
		if (error || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			TRACE(("Read error code %x cmd error %d\n", error, result));
			if (error == SCECdErEOM || error == SCECdErSFRMTNG)
				saved_error = error;
			else
				goto finish;
		}
		fill_bank ^= 1;
		dma_pending = 1;
		pending_bytes = chunk_bytes;
		bytes_left -= pending_bytes;
		byte_offset += pending_bytes;
	}
	dma_bank = fill_bank ^ 1;
	if (sector_offset)
		optimized_memcpy(read_buffers[dma_bank], read_buffers[dma_bank] + sector_offset, pending_bytes);
	SET_DMA(data_dma, read_buffers[dma_bank], ee_dest, pending_bytes);
	START_DMA(data_dma, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;

	if (tail_bytes) {
		sector_offset = byte_offset % sector_size;
		TRACE(("2 CD_READ LBN= %d sectors= %d\n", request->lsn + byte_offset / sector_size, 2));
		if (!full_read)
			result = sceCdReadCDDA(request->lsn + byte_offset / sector_size, 2, read_buffers[0], mode);
		else
			result = sceCdReadFull(request->lsn + byte_offset / sector_size, 2, read_buffers[0], mode);
		sceCdSync(CD_SYNC_TIMEOUT);
		error = sceCdGetError();
		if (error || !result) {
			if (!result)
				sceCdSC(CD_SC_SET_ERROR, &read_error);
			TRACE(("Read error code %x cmd error %d\n", error, result));
			if (error == SCECdErEOM || error == SCECdErSFRMTNG)
				saved_error = error;
			else
				tail_bytes = 0;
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
	SET_DMA(data_dma, &edges, request->edges, sizeof(edges));
	START_DMA(data_dma, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	if (saved_error)
		sceCdSC(CD_SC_SET_ERROR, &saved_error);
	TRACE(("read end\n"));
	memcpy(out, &byte_offset, sizeof(byte_offset));
}

#define AUDIO_TRANSFER_DONE 0xff
#define AUDIO_BANKS         5
#define AUDIO_BANK_BYTES    (CHUNK_SECTORS * CDDA_SUBQ_BYTES)
#define AUDIO_SKIP_SECTORS  29
#define BANK_STATUS bank_full[0], bank_full[1], bank_full[2], bank_full[3], bank_full[4], write_bank, read_bank

static u_int cdda_read_complete(int event);

/* The audio requests count bytes. STM_INIT supplies the EE address for
 * status updates. STM_START can prefill the ring before the callback runs. */
static void stream_cdda(cdstm_devctl *request, int size, u_char *out)
{
	static sceSifDmaData stream_dma, status_dma;
	int address = 0;
	int result, i, intr_state;
	u_int request_bytes, bytes_left, dma_bytes, dma_id, lsn;
	u_int available;
	int command, bank_bytes, previous_bank, prefill_banks;
	u_char *dest;

	dest = request->buffer;
	request_bytes = request->posszarg2;
	command = request->cmdid;
	lsn = request->posszarg1;
	read_mode.datapattern = request->rmode.datapattern;
	read_mode.trycount = request->rmode.trycount;
	read_mode.spindlctrl = request->rmode.spindlctrl;
	switch (read_mode.datapattern) {
	case SCECdSecS2352:
		audio_sector_size = CDDA_BYTES;
		break;
	case SCECdSecS2368:
		audio_sector_size = CDDA_SUBQ_BYTES;
		break;
	case SCECdSecS2448:
		audio_sector_size = CDDA_SUBCHANNEL_BYTES;
		break;
	default:
		audio_sector_size = CDDA_BYTES;
		break;
	}
	bank_bytes = audio_sector_size * CHUNK_SECTORS; /* NOTE: bug: 2448 bytes per sector exceed the bank capacity. */
	if (command == STM_INIT) {
		if (!stream_buffer)
			stream_buffer = AllocSysMemory(ALLOC_LAST, AUDIO_BANKS * AUDIO_BANK_BYTES, &address);
		sceCdstm1Cb((void (*)(int))cdda_read_complete);
		status_addr = request->buffer;
		result = 0;
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_STAT) {
		int bank = read_bank;
		int producer = write_bank;

		for (i = 0; i < AUDIO_BANKS; i++) {
			if (!bank_full[bank] || producer == bank)
				break;
			if (++bank >= AUDIO_BANKS)
				bank = 0;
		}
		i *= bank_bytes;
		memcpy(out, &i, sizeof(i));
		return;
	}
	if (command == STM_STOP) {
		sceCdSC(CD_STREAM_OFF, &drive_error);
		sceCdSync(CD_SYNC_WAIT);
		bank_sector = 0;
		current_sector = NULL;
		write_bank = 0;
		result = 0;
		memcpy(out, &result, sizeof(result));
		return;
	}
	if (command == STM_SEEK) {
		sceCdSC(CD_STREAM_OFF, &drive_error);
		sceCdSync(CD_SYNC_WAIT);
		bank_sector = 0;
		current_sector = NULL;
		write_bank = 0;
		request_bytes = 0;
		command = STM_START;
	}
	if (command == STM_START) {
		sceCdSC(CD_STREAM_OFF, &drive_error);
		for (i = 0; i < AUDIO_BANKS; i++)
			bank_full[i] = 0;
		next_lsn = lsn;
		read_offset = 0;
		read_bank = 0;
		prefill_banks = request_bytes / bank_bytes;
		if (request_bytes % bank_bytes)
			prefill_banks++;
		for (write_bank = 0; write_bank < prefill_banks; write_bank++) {
			sceCdReadCDDA(next_lsn, CHUNK_SECTORS, stream_buffer,
			    (sceCdRMode *)&read_mode); /* NOTE: bug: prefills only the first bank. */
			sceCdSync(CD_SYNC_WAIT);
			next_lsn += CHUNK_SECTORS;
			bank_full[write_bank] = 1;
		}
		sceCdSync(CD_SYNC_WAIT);
		starting = STREAM_STARTING;
		sceCdSC(CD_STREAM_EE, &drive_error);
		sceCdNop();
	}
	result = -1;
	bytes_left = request_bytes;
	while (bytes_left) {
		if (!bank_full[read_bank]) {
			VERBOSE_KPRINTF(1,
			    ("CD read buffer over run %d %d %d %d %d gp %d pp %d ecode= %d\n", BANK_STATUS,
			        stream_error));
			previous_bank = read_bank;
			read_bank++;
			if (read_bank >= AUDIO_BANKS)
				read_bank = 0;
			if (!bank_full[read_bank])
				read_bank = previous_bank;
			result = request_bytes - bytes_left;
			break;
		}
		available = bank_bytes - read_offset;
		dma_bytes = bytes_left;
		if (available < bytes_left)
			dma_bytes = available;
		SET_DMA(stream_dma, stream_buffer + read_bank * AUDIO_BANK_BYTES + read_offset, dest, dma_bytes);
		START_DMA(stream_dma, dma_id, intr_state);
		read_offset += dma_bytes;
		while (sceSifDmaStat(dma_id) >= 0)
			;
		if (read_offset >= bank_bytes) {
			read_offset = 0;
			bank_full[read_bank] = 0;
			previous_bank = read_bank;
			read_bank++;
			if (read_bank >= AUDIO_BANKS)
				read_bank = 0;
			if (!bank_full[read_bank] || write_bank == read_bank) {
				read_bank = previous_bank;
				VERBOSE_KPRINTF(1,
				    ("CD read buffer over run %d %d %d %d %d gp %d pp %d ecode= %x\n", BANK_STATUS,
				        stream_error));
				bytes_left -= dma_bytes;
				result = request_bytes - bytes_left;
				break;
			}
		}
		bytes_left -= dma_bytes;
		dest += dma_bytes;
	}
	if (result == -1)
		result = request_bytes;
	if (!sceCdSC(CD_SC_GET_STREAM, &drive_error)) {
		if (result)
			result = -result;
		else
			result = -1;
	}
	stream_status = AUDIO_TRANSFER_DONE;
	SET_DMA(status_dma, &stream_status, status_addr, sizeof(stream_status));
	START_DMA(status_dma, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	TRACE(("stream return %d\n", result));
	memcpy(out, &result, sizeof(result));
}

static u_int cdda_read_complete(int event)
{
	static u_int bank_lsn;
	int i, previous_bank;

	sceCdSC(CD_SC_GET_STREAM, &drive_error);
	VERBOSE_KPRINTF(1, ("Intr DA lbn=%d Read call err= %02x count= %d\n", next_lsn, drive_error, error_count));
	read_mode.trycount = 1;
	if (drive_error) {
		if (drive_error == SCECdErEOM || drive_error == SCECdErIPI) {
			sceCdSC(CD_STREAM_OFF, &drive_error);
			VERBOSE_KPRINTF(1, ("********** DA Ended  or Break *************\n"));
			current_sector = NULL;
			bank_sector = 0;
			return 0;
		}
		if (current_sector) {
			for (i = 0; i < audio_sector_size / (int)sizeof(int); i++)
				*(int *)current_sector = 0; /* NOTE: bug: clears the same word each time. */
		}
		if (drive_error == SCECdErREAD) {
			if (stream_retries < RETRY_COUNT) {
				read_mode.trycount = RETRY_COUNT;
				stream_retries++;
			} else {
				next_lsn += AUDIO_SKIP_SECTORS;
				stream_retries = 0;
				bank_lsn = next_lsn; /* redundant as written */
			}
			bank_lsn = next_lsn;
		}
		error_count++;
	} else {
		stream_retries = 0;
	}

	if (bank_sector) {
		current_sector = stream_buffer + write_bank * AUDIO_BANK_BYTES + audio_sector_size * bank_sector;
		sceCdReadCDDA(next_lsn, 1, current_sector, (sceCdRMode *)&read_mode);
		next_lsn++;
		bank_sector++;
		if (bank_sector >= CHUNK_SECTORS)
			bank_sector = 0;
		return 0;
	}

	if (!starting) {
		bank_full[write_bank] = 1;
		previous_bank = write_bank;
		write_bank++;
		if (write_bank >= AUDIO_BANKS)
			write_bank = 0;
		sceCdSC(CD_SC_GET_STREAM, &stream_error);
		if (bank_full[write_bank] || read_bank == write_bank) {
			write_bank = previous_bank;
			bank_full[write_bank] = 0;
			VERBOSE_KPRINTF(1,
			    ("DA read Full %d %d %d %d %d gp %d pp %d spn %d ADDR %08x ADDR %08x\n", BANK_STATUS,
			        read_mode.spindlctrl, stream_buffer, read_buffers));
			sceCdReadCDDA(bank_lsn, 1, read_buffers[0], (sceCdRMode *)&read_mode);
			current_sector = NULL;
			bank_sector = 0;
			return 0;
		}
	}
	bank_lsn = next_lsn;
	starting = 0;
	current_sector = stream_buffer + write_bank * AUDIO_BANK_BYTES;
	sceCdReadCDDA(next_lsn, 1, current_sector, (sceCdRMode *)&read_mode);
	next_lsn++;
	bank_sector = 1;
	return 0;
}

static void *disk_ready(u_int fno, void *buffer, int size)
{
	int mode = *(int *)buffer;
	int result, type;
	int unused;
	u_long bits;

	VERBOSE_KPRINTF(1, ("DISK READY call 0x%02x\n", CDVDreg_STATUS));
	switch (mode) {
	case CD_READY_WAIT:
		VERBOSE_KPRINTF(1, ("Wait Drive Ready %x\n", CDVDreg_READY));
		drive_event = sceCdSC(CD_SC_INTR_EVENT, &unused);
		type = CDVDreg_TYPE;
		while ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) != CDVD_READY_DRDY
		    || sceCdSC(CD_SC_READ2_FLAG, &unused) || (type >= SCECdDETCT && type <= SCECdDETCTDVDD)) {
			VERBOSE_KPRINTF(2, ("Wait Drive Ready %x\n", CDVDreg_READY));
			DelayThread(READY_POLL_US);
			WaitEventFlag(drive_event, INTR_EF_NCMD_DONE, WEF_AND, &bits);
			type = CDVDreg_TYPE;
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
	result = sceCdGetToc(toc_read_buffer);
	TRACE(("GET TOC called\n"));
	toc_dma.data = (u_int)toc_read_buffer;
	toc_dma.addr = (u_int)in->dest;
	toc_dma.size = DVD_TOC_BYTES;
	toc_dma.mode = 0;
	START_DMA(toc_dma, dma_id, intr_state);
	while (sceSifDmaStat(dma_id) >= 0)
		;
	switch (CDVDreg_TYPE) {
	case SCECdPS2DVD:
	case SCECdDVDVR:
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

static void get_disk_type(void *in, int size, struct cd_sreply *out)
{
	out->result = sceCdGetDiskType();
}

static void get_drive_status(void *in, int size, struct cd_sreply *out)
{
	out->result = sceCdStatus();
}

static void set_media_mode(const struct cd_mmode_arg *in, int size, struct cd_sreply *out)
{
	if (size == sizeof(in->media) || !in->flag)
		out->result = sceCdMmode(in->media);
}

static void set_thread_priority(const int *in, int size, struct cd_sreply *out)
{
	TRACE(("Set Priority\n"));
	out->result = sceCdChangeThreadPriority(*in);
}

/* The drive can be busy again by the time the waiting thread runs. */
#define SCMD_RETRIES        3
#define SCMD_READY          1
#define ISSUE_SCMD(result, call)                           \
    do {                                                   \
        WaitEventFlag(scmd_event, SCMD_READY, WEF_AND, &bits); \
        (result) = (call);                                 \
    } while (0)

#define RUN_SCMD(result, call)                             \
    do {                                                   \
        ISSUE_SCMD(result, call);                          \
    } while (!(result) && retry++ < SCMD_RETRIES)

/* Commands with a single argument and a drive status reply. */
#define RUN_SCMD_ARG(out, command, arg)                    \
    do {                                                   \
        WaitEventFlag(scmd_event, SCMD_READY, WEF_AND, &bits); \
        (out)->result = command(arg, &(out)->stat);        \
    } while (!(out)->result && retry++ < SCMD_RETRIES)

static void read_subq(void *in, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	struct cd_sreply *out;

	TRACE(("READ SUBQ call \n"));
	out = &reply->scmd;
	RUN_SCMD_ARG(out, sceCdReadSUBQ, out->data);
}

static void cancel_power(void *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("CancelPOffRdy\n"));
	RUN_SCMD(out->result, sceCdCancelPOffRdy(&out->stat));
}

static void power_off(void *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("PowerOff\n"));
	RUN_SCMD(out->result, sceCdPowerOff(&out->stat));
}

static void set_audio_output(const int *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("Ctrl Audio Digital out call \n"));
	RUN_SCMD_ARG(out, sceCdCtrlADout, *in);
}

static void set_auto_adjust(const int *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("Auto Ajust Ctrl call \n"));
	RUN_SCMD_ARG(out, sceCdAutoAdjustCtrl, *in);
}

static void read_wakeup(void *in, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	struct cd_wakeup_reply *out = &reply->wakeup;
	struct cd_wakeup *time = &out->time;

	RUN_SCMD(out->result, sceCdReadWakeUpTime(&time->clock, &time->userdata, &time->reason, &time->flags));
}

static void write_wakeup(const struct cd_wakeup *inbuf, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	const struct cd_wakeup *in = inbuf;
	struct cd_wakeup_reply *out = &reply->wakeup;

	RUN_SCMD(out->result, sceCdWriteWakeUpTime(&in->clock, in->userdata, in->flags));
	memcpy(&out->time.clock, &in->clock, sizeof(in->clock));
}

static void set_remote_bypass(const int *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("sceCdRcBypassCtl \n"));
	RUN_SCMD_ARG(out, sceCdRcBypassCtl, *in);
}

static void send_scmd_1d(void *in, int size, union cd_rpc_reply *reply)
{
	u_int retry = 0;
	u_long bits;
	struct cd_scmd1d_reply *out;

	out = &reply->scmd1d;
	RUN_SCMD(out->result, sceCdSendSCmd1D(&out->values[0], &out->values[1], &out->values[2], &out->stat));
}

static void remote_control(const u_int *in, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	struct cd_sreply *out = &reply->scmd;

	RUN_SCMD_ARG(out, sceRemote2_7, *in);
}

static void read_clock(void *in, int size, struct cd_clock_reply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("READ RTC call \n"));
	RUN_SCMD(out->result, sceCdReadClock(&out->clock));
}

static void write_clock(sceCdCLOCK *buffer, int size, union cd_rpc_reply *reply)
{
	int retry;
	u_long bits;
	sceCdCLOCK *in;
	struct cd_clock_reply *out;

	in = buffer;
	retry = 0;
	TRACE(("WRITE RTC call 0x%08x\n", in));
	out = &reply->rtc;
	RUN_SCMD(out->result, sceCdWriteClock(in));
	out->clock = *in;
}

/* Configuration replies start with the result and drive status words.
 * ReadConfig appends the requested blocks after them. */
static void open_config(const int *in, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	struct cd_sreply *out;
	int config, blocks, block, mode;

	TRACE(("OpenConfig call \n"));
	out = &reply->scmd;
	config = *in;
	mode = config & 0xff;
	block = (config >> 8) & 0xff;
	blocks = (config >> 16) & 0xff;
	RUN_SCMD(out->result, sceCdOpenConfig(block, mode, blocks, &out->stat));
	TRACE(("sceCdOpenConfig blk %d ret %d\n", blocks, out->result));
}

static void close_config(void *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("CloseConfig call \n"));
	RUN_SCMD(out->result, sceCdCloseConfig(&out->stat));
	TRACE(("readConfig ret %d : status %d\n", out->result, out->stat));
}

static void read_config(void *in, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	struct cd_sreply *out;

	TRACE(("ReadConfig call \n"));
	out = &reply->scmd;
	RUN_SCMD_ARG(out, sceCdReadConfig, out->data);
	TRACE(("readConfig ret %d : status %d\n", out->result, out->stat));
}

static void write_config(u_char *inbuf, int size, union cd_rpc_reply *reply)
{
	int retry = 0;
	u_long bits;
	u_char *in;
	struct cd_sreply *out;

	TRACE(("WriteConfig call \n"));
	in = inbuf;
	out = &reply->scmd;
	RUN_SCMD_ARG(out, sceCdWriteConfig, in);
	TRACE(("writeConfig ret %d : status %d\n", out->result, out->stat));
}

static void read_disk_id(void *in, int size, struct cd_disk_id_reply *out)
{
	u_int id[4];

	TRACE(("sceCdReadDiskID call\n"));
	out->result = sceCdReadDiskID(id);
	memcpy(out->id, id, sizeof(out->id)); /* NOTE: bug: the sixth byte is uninitialized. */
}

static void apply_scmd(struct cd_scmd_arg *in, int size, u_char *out)
{
	u_char reply[SCMD_REPLY_SIZE];

	TRACE(("DEC SET call 0x%08x\n", in));
	sceCdApplySCmd(in->cmd, in->data, in->size, reply);
	memcpy(out, reply, sizeof(reply)); /* NOTE: bug: timeout leaves reply unset. */
}

static void apply_ncmd(struct cd_ncmd_arg *in, int size, int *out)
{
	int result = sceCdApplyNCmd(in->cmd, in->data, in->size);

	*out = result;
	sceCdSync(CD_SYNC_WAIT2);
}

static void get_drive_error(void *in, int size, struct cd_sreply *out)
{
	out->result = sceCdGetError();
}

static void tray_request(const int *in, int size, struct cd_sreply *out)
{
	int retry = 0;
	u_long bits;

	TRACE(("Tray req call \n"));
	RUN_SCMD_ARG(out, sceCdTrayReq, *in);
}

static void set_timeout(const struct cd_timeout_arg *in, int size, struct cd_sreply *out)
{
	TRACE(("Set Timeout from ee\n"));
	out->result = sceCdSetTimeout(in->selector, in->timeout_ms);
}

static void get_dual_layer_info(void *in, int size, struct cd_dual_reply *out)
{
	TRACE(("sceCdReadDvdDualInfo\n"));
	out->result = sceCdReadDvdDualInfo(&out->on_dual, &out->layer1_start);
}

static int ncmd_ready(void)
{
	int unused;
	int type = CDVDreg_TYPE;

	if ((CDVDreg_READY & (CDVD_READY_BUSY | CDVD_READY_DRDY)) == CDVD_READY_DRDY
	    && !sceCdSC(CD_SC_READ2_FLAG, &unused) && sceCdSC(CD_SC_NOP, &unused)
	    && (type < SCECdDETCT || type > SCECdDETCTDVDD))
		return SCECdComplete;
	TRACE(("Drive Not Ready\n"));
	return SCECdNotReady;
}

static void *ncmd_rpc(u_int fno, void *buffer, int size)
{
	int rpc, is_dvd;

	ncmd_busy = 1;
	sceCdSC(CD_SC_EE_RPC, (int *)&fno);
	is_dvd = CDVDreg_TYPE == SCECdPS2DVD;
	switch (fno) {
	case CD_NCMD_READ:
		read_ee_checked(buffer, size, ncmd_result.bytes, is_dvd, !sceCdSC(CD_SC_CD36KEY, &rpc), 0);
		break;
	case CD_NCMD_READ_DECODE: {
		int decode_enabled = !drive->no_dec_flag;

		read_ee_checked(buffer, size, ncmd_result.bytes, is_dvd, CHECK_SECTOR_ID, decode_enabled);
		break;
	}
	case CD_NCMD_READCHAIN:
		read_chain(buffer, size, &ncmd_result.result);
		break;
	case CD_NCMD_READ_CDDA:
		read_cdda(buffer, size, ncmd_result.bytes, 0);
		break;
	case CD_NCMD_READ_FULL:
		read_cdda(buffer, size, ncmd_result.bytes, 1);
		break;
	case CD_NCMD_STREAM_CDDA:
		stream_cdda(buffer, size, ncmd_result.bytes);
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
		apply_ncmd(buffer, size, &ncmd_result.result);
		break;
	case CD_NCMD_READIOP:
		read_iop(buffer, size, &ncmd_result.result);
		break;
	case CD_NCMD_STREAM:
		if (devctl("cdrom_stm0:", STM_DEVCTL_EE, buffer, size, ncmd_result.bytes, sizeof(int)) < 0)
			ncmd_result.result = 0;
		break;
	case CD_NCMD_DISKREADY:
		ncmd_result.result = ncmd_ready();
		break;
	case CD_NCMD_READ_DISK_ID:
		read_disk_id(buffer, size, &ncmd_result.disk_id);
		break;
	default:
		TRACE(("sce_cdvd no block IO :unrecognized code %x\n", fno));
		ncmd_result.result = 0;
	}
	rpc = 0;
	sceCdSC(CD_SC_EE_RPC, &rpc);
	ncmd_busy = 0;
	return &ncmd_result;
}

static void *scmd_rpc(u_int fno, void *buffer, int size)
{
	TRACE(("sce_cdvd S cmd start %d\n", fno));
	scmd_busy = 1;
	switch (fno) {
	case CD_SCMD_GETDISKTYPE:
		get_disk_type(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_READCLOCK:
		read_clock(buffer, size, &scmd_result.rtc);
		break;
	case CD_SCMD_WRITECLOCK:
		write_clock(buffer, size, &scmd_result);
		break;
	case CD_SCMD_GETERROR:
		get_drive_error(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_TRAYREQ:
		tray_request(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_SCMD:
		apply_scmd(buffer, size, scmd_result.bytes);
		break;
	case CD_SCMD_STATUS:
		get_drive_status(buffer, size, &scmd_result.scmd);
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
	case CD_SCMD_READ_SUBQ:
		read_subq(buffer, size, &scmd_result);
		break;
	case CD_SCMD_CTRL_ADOUT:
		set_audio_output(buffer, size, &scmd_result.scmd);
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
	case CD_SCMD_AUTO_ADJUST:
		set_auto_adjust(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_CANCEL_POFF:
		cancel_power(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_READ_WAKEUP:
		read_wakeup(buffer, size, &scmd_result);
		break;
	case CD_SCMD_WRITE_WAKEUP:
		write_wakeup(buffer, size, &scmd_result);
		break;
	case CD_SCMD_REMOTE2_7:
		remote_control(buffer, size, &scmd_result);
		break;
	case CD_SCMD_SEND_SCMD1D:
		send_scmd_1d(buffer, size, &scmd_result);
		break;
	case CD_SCMD_RC_BYPASS:
		set_remote_bypass(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_POWEROFF:
		power_off(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_TIMEOUT:
		set_timeout(buffer, size, &scmd_result.scmd);
		break;
	case CD_SCMD_DUAL_INFO:
		get_dual_layer_info(buffer, size, &scmd_result.dual);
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
			while (!(dma_id = sceSifSendCmd(CD_POFF_CMD, &packet, sizeof(packet), NULL, NULL, 0)))
				DelayThread(DMA_RETRY_US);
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

static int ready_thread(void *arg)
{
	sceSifSetRpcQueue(&ready_queue, GetThreadId());
	sceSifRegisterRpc(&ready_server2, CD_SERVER_DISKREADY2, disk_ready, ready_buffer, NULL, NULL, &ready_queue);
	sceSifRpcLoop(&ready_queue);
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
