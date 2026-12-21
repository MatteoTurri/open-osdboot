/* CD/DVD, SBIOS calls 176 to 195, through the four RPC servers of cdvdfsv on
 * the IOP. The four clients share a pair of buffers. A request can span
 * several calls to the IOP. */

#include <cdvd_rpc.h>
#include "sifrpc.h"
#include "cdvd.h"

#ifdef CDVD_DEBUG
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* Complete the request with result 0 and return if a precondition fails. */
#define SBR_CHECK(arg, cond) \
    do { \
        if (!(cond)) { \
            DPRINTF(("cdvd: %s failed\n", #cond)); \
            SBR_RESULT(arg, 0); \
            return 0; \
        } \
    } while (0)

#define CDVDFSV_VERSION     0x20e

#define SCECdINoD       1
#define SCECdEXIT       5
#define CDVD_CDDA       0x80
#define CDVD_TOC_SIZE(media) ((media) ? 2064 : 1024)

/* The first cache line can hold progress or a separate S-command. */
#define CDVD_PACKET (EE_CACHE_LINE / sizeof(int))
#define CDVD_STREAM_STATUS_WORD (CDVD_PACKET + 8)

#define CDVD_ADOUT_START 0
#define CDVD_ADOUT_STOP  2

struct cdvd_init_reply {
	int result;
	int server_version;
	int driver_version;
	int debug;
};

struct cdvd_reply {
	int result;
	union {
		int media;
		int traycount;
		int stat;
	} value;
};

struct cdvd_clock_reply {
	int result;
	struct sbr_cdvd_rtc_arg rtc;
};

#define CDVD_TOC_REQUEST_SIZE 12
#define CDVD_CLOCK_REPLY_SIZE 16

struct cdvd_fragments {
	int size1; /* bytes before the first full cache line */
	int size2; /* bytes after the last full cache line */
	void *dest1;
	void *dest2;
	u_char buf1[EE_CACHE_LINE];
	u_char buf2[EE_CACHE_LINE];
};

struct cdvd_read {
	u_int lbn;
	u_int sectors;
	u_int buf;
	struct sceCdRMode mode;
	u_int fragments;
	u_int progress;
};

struct cdvd_stream {
	u_int lbn;
	int size;
	void *buf;
	u_int command;
	struct sceCdRMode mode;
};

static int cdvdInited = 0;
static int powerHandlerInstalled = 0;
static int powerDisabled = 1;

static sceSifClientData initClient;
static sceSifClientData readyClient;
static sceSifClientData ncmdClient;
static sceSifClientData scmdClient;
static u_int cdvdSend[256] __attribute__((aligned(EE_CACHE_LINE)));
static int cdvdReply[768] __attribute__((aligned(EE_CACHE_LINE)));
static sb_cdvd_powerhook powerHook;
static void *powerArg;
static int configBlocks;        /* blocks of the open configuration */

static void _cdvd_bind_init_end(void *p);
static void _cdvd_bind_ready_end(void *p);
static void _cdvd_bind_ncmd_end(void *p);
static void _cdvd_bind_scmd_end(void *p);
static void _cdvd_init_end(void *p);
static void _cdvd_reinit_end(void *p);
static void _cdvd_reset_end(void *p);
static void _cdvd_reset_init_end(void *p);
static void install_power_handler(void);
static void power_handler(void *packet, void *data);
static void _cdvd_config_end(void *p);
static void _cdvd_readconfig_end(void *p);
static void _cdvd_rcbyctl_end(void *p);

int sbcall_cdvdinit(struct sbr_common_arg *arg)
{
	int ret;

	DPRINTF(("cdvd: init\n"));
	if (cdvdInited) {
		ret = sceSifCallRpc(&scmdClient, CD_SCMD_STATUS, SIF_RPCM_NOWAIT, 0, 0, cdvdReply, sizeof(*cdvdReply),
		    _cdvd_reinit_end, arg);
	} else {
		ret = sceSifBindRpc(&initClient, CD_SERVER_INIT, SIF_RPCM_NOWAIT, _cdvd_bind_init_end, arg);
	}
	return ret;
}

static void _cdvd_bind_init_end(void *p)
{
	struct sbr_common_arg *arg = p;

	DPRINTF(("cdvd: init server %p\n", initClient.serve));
	if (!initClient.serve) {
		SBR_RESULT(arg, -2); /* NOTE: bug: the next RPC can outlive the request */
	}
	if (sceSifBindRpc(&readyClient, CD_SERVER_DISKREADY, SIF_RPCM_NOWAIT, _cdvd_bind_ready_end, arg) < 0) {
		SBR_RESULT(arg, -1);
	}
}

static void _cdvd_bind_ready_end(void *p)
{
	struct sbr_common_arg *arg = p;

	DPRINTF(("cdvd: ready server %p\n", readyClient.serve));
	if (!readyClient.serve) {
		SBR_RESULT(arg, -2); /* NOTE: bug: the next RPC can outlive the request */
	}
	if (sceSifBindRpc(&ncmdClient, CD_SERVER_NCMD, SIF_RPCM_NOWAIT, _cdvd_bind_ncmd_end, arg) < 0) {
		SBR_RESULT(arg, -1);
	}
}

static void _cdvd_bind_ncmd_end(void *p)
{
	struct sbr_common_arg *arg = p;

	DPRINTF(("cdvd: ncmd server %p\n", ncmdClient.serve));
	if (!ncmdClient.serve) {
		SBR_RESULT(arg, -2); /* NOTE: bug: the next RPC can outlive the request */
	}
	if (sceSifBindRpc(&scmdClient, CD_SERVER_SCMD, SIF_RPCM_NOWAIT, _cdvd_bind_scmd_end, arg) < 0) {
		SBR_RESULT(arg, -1);
	}
}

static void _cdvd_bind_scmd_end(void *p)
{
	struct sbr_common_arg *arg = p;
	u_int *send = cdvdSend;

	DPRINTF(("cdvd: scmd server %p\n", scmdClient.serve));
	if (!scmdClient.serve) {
		SBR_RESULT(arg, -2); /* NOTE: bug: the next RPC can outlive the request */
	}
	send[0] = SCECdINoD;
	if (sceSifCallRpc(&initClient, 0, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	        sizeof(struct cdvd_init_reply), _cdvd_init_end, arg)
	    < 0) {
		SBR_RESULT(arg, -1);
	}
}

static void _cdvd_init_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct cdvd_init_reply *reply = (void *)cdvdReply;

	if (reply->result != 1 || reply->server_version != CDVDFSV_VERSION) {
		arg->result = -2;
	} else {
		arg->result = 0;
	}
	/* A failed version check still enables power callbacks. */
	cdvdInited = 1;
	install_power_handler();
	powerDisabled = 0;
	arg->func(arg->para, arg->result);
}

static void _cdvd_reinit_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, 0);
}

int sbcall_cdvdreset(struct sbr_common_arg *arg)
{
	int ret;
	u_int *send = cdvdSend;

	DPRINTF(("cdvd: reset\n"));
	powerDisabled = 1;
	DPRINTF(("cdvd: exit drive\n"));
	send[0] = SCECdEXIT;
	ret = sceSifCallRpc(&initClient, 0, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	    sizeof(struct cdvd_init_reply), _cdvd_reset_end, arg);
	if (ret < 0) {
		powerDisabled = 0;
	}
	return ret;
}

static void _cdvd_reset_end(void *p)
{
	struct sbr_common_arg *arg = p;
	u_int *send = cdvdSend;
	int *reply = cdvdReply;

	send[0] = SCECdINoD;
	if (reply[0] != 1
	    || sceSifCallRpc(&initClient, 0, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	           sizeof(struct cdvd_init_reply), _cdvd_reset_init_end, arg)
	        < 0) {
		powerDisabled = 0;
		SBR_RESULT(arg, -1);
	}
}

static void _cdvd_reset_init_end(void *p)
{
	struct sbr_common_arg *arg = p;
	volatile int *reply = cdvdReply;

	powerDisabled = 0;
	SBR_RESULT(arg, reply[0]);
}

static void _cdvd_ready_end(void *p)
{
	struct sbr_common_arg *arg = p;
	int *reply = cdvdReply;

	SBR_RESULT(arg, reply[0]);
}

int sbcall_cdvdready(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_ready_arg *a = arg->arg;
	u_int *send = cdvdSend;

	send[0] = a->mode;
	return sceSifCallRpc(&readyClient, 0, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply, sizeof(*cdvdReply),
	    _cdvd_ready_end, arg);
}

/* DMA handles whole cache lines. Copy the two partial lines through KSEG0. */
static void cdvd_copy_fragments(struct cdvd_fragments *f)
{
	if (f->size1 > 0) {
		memcpy((void *)KSEG0ADDR(f->dest1), f->buf1, f->size1);
	}
	if (f->size2 > 0) {
		memcpy((void *)KSEG0ADDR(f->dest2), f->buf2, f->size2);
	}
}

static void _cdvd_read_end(void *p)
{
	struct sbr_common_arg *arg = p;

	arg->result = 0;
	cdvd_copy_fragments((void *)cdvdReply);
	arg->func(arg->para, arg->result);
}

int sbcall_cdvdread(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_read_arg *a = arg->arg;
	struct cdvd_fragments *fragments = (void *)cdvdReply;
	u_int *progress = cdvdSend;
	volatile struct cdvd_read *read = (void *)&cdvdSend[CDVD_PACKET];
	int pattern = a->rmode->datapattern & ~CDVD_CDDA;
	int cmd, size;

	if (a->rmode->datapattern & CDVD_CDDA) {
		cmd = CD_NCMD_READ_FULL;
		switch (pattern) {
		case SCECdSecS2352:
			size = 2352;
			break;
		case SCECdSecS2368:
			size = 2368;
			break;
		case SCECdSecS2448:
			size = 2448;
			break;
		default:
			return -1;
		}
	} else {
		cmd = CD_NCMD_READ;
		switch (pattern) {
		case SCECdSecS2048:
			size = 2048;
			break;
		case SCECdSecS2328:
			size = 2328;
			break;
		case SCECdSecS2340:
			size = 2340;
			break;
		default:
			return -1;
		}
	}

	sceSifWriteBackDCache(fragments, sizeof(*fragments));
	sceSifWriteBackDCache(progress, sizeof(*progress));
	sceSifWriteBackDCache(a->buf, a->sectors * size);

	read->lbn = a->lbn;
	read->sectors = a->sectors;
	read->buf = PHYSADDR(a->buf);
	read->mode.trycount = a->rmode->trycount;
	read->mode.spindlctrl = a->rmode->spindlctrl;
	read->mode.datapattern = pattern;
	read->fragments = PHYSADDR(fragments);
	read->progress = PHYSADDR(progress);
	return sceSifCallRpc(&ncmdClient, cmd, SIF_RPCM_NOWAIT, (void *)read, sizeof(*read), 0, 0, _cdvd_read_end, arg);
}

static void _cdvd_stop_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, 0);
}

int sbcall_cdvdstop(struct sbr_common_arg *arg)
{
	return sceSifCallRpc(&ncmdClient, CD_NCMD_STOP, SIF_RPCM_NOWAIT, 0, 0, 0, 0, _cdvd_stop_end, arg);
}

static void _cdvd_gettoc_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct cdvd_reply *reply = (void *)cdvdReply;
	struct sbr_cdvd_gettoc_arg *a = arg->arg;
	void *toc = &cdvdReply[CDVD_PACKET];

	arg->result = reply->result == 1 ? 0 : -1;
	a->media = reply->value.media;
	a->len = a->len < CDVD_TOC_SIZE(a->media) ? a->len : CDVD_TOC_SIZE(a->media);
	memcpy(a->buf, toc, a->len);
	arg->func(arg->para, arg->result);
}

int sbcall_cdvdgettoc(struct sbr_common_arg *arg)
{
	void *toc = &cdvdReply[CDVD_PACKET];
	u_int *send = cdvdSend;

	sceSifWriteBackDCache(cdvdReply, sizeof(cdvdReply));
	send[0] = (u_int)toc;
	return sceSifCallRpc(&ncmdClient, CD_NCMD_GETTOC, SIF_RPCM_NOWAIT, send, CDVD_TOC_REQUEST_SIZE, cdvdReply,
	    sizeof(struct cdvd_reply), _cdvd_gettoc_end, arg);
}

static void _cdvd_readrtc_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_cdvd_rtc_arg *a = arg->arg;
	struct cdvd_clock_reply *reply = (void *)cdvdReply;

	arg->result = reply->result;
	*a = reply->rtc;
	arg->func(arg->para, arg->result);
}

int sbcall_cdvdreadrtc(struct sbr_common_arg *arg)
{
	return sceSifCallRpc(&scmdClient, CD_SCMD_READCLOCK, SIF_RPCM_NOWAIT, 0, 0, cdvdReply, CDVD_CLOCK_REPLY_SIZE,
	    _cdvd_readrtc_end, arg);
}

static void _cdvd_writertc_end(void *p)
{
	struct sbr_common_arg *arg = p;
	int *reply = cdvdReply;

	SBR_RESULT(arg, reply[0]);
}

#define BCD2BIN(x) (((x) >> 4) * 10 + ((x) & 15))
#define BIN2BCD(x) (((x) / 10 << 4) + (x) % 10)

static __inline__ int invalid_bcd(u_char bcd, int *v)
{
	*v = BCD2BIN(bcd);
	return BIN2BCD(*v) != bcd;
}

int sbcall_cdvdwritertc(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_rtc_arg *a = arg->arg;
	struct sbr_cdvd_rtc_arg *rtc = (void *)cdvdReply;
	int second, minute, hour, day, month, year;

	/* The IOP overwrites the clock with the result. */
	*rtc = *a;
	if (invalid_bcd(rtc->second, &second) || invalid_bcd(rtc->minute, &minute) || invalid_bcd(rtc->hour, &hour)
	    || invalid_bcd(rtc->day, &day) || invalid_bcd(rtc->month, &month) || invalid_bcd(rtc->year, &year)
	    || second < 0 || second > 59 || minute < 0 || minute > 59 || hour < 0 || hour > 23 || day < 1 || day > 31
	    || month < 1 || month > 12 || year < 0 || year > 99) {
		DPRINTF(("cdvd: invalid clock\n"));
		return -1;
	}
	return sceSifCallRpc(&scmdClient, CD_SCMD_WRITECLOCK, SIF_RPCM_NOWAIT, rtc, sizeof(*rtc), cdvdReply,
	    CDVD_CLOCK_REPLY_SIZE, _cdvd_writertc_end, arg);
}

static void _cdvd_mmode_end(void *p)
{
	struct sbr_common_arg *arg = p;
	int *reply = cdvdReply;

	SBR_RESULT(arg, reply[0]);
}

int sbcall_cdvdmmode(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_mmode_arg *a = arg->arg;
	u_int *send = cdvdSend;

	send[0] = a->media;
	return sceSifCallRpc(&scmdClient, CD_SCMD_MMODE, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	    sizeof(*cdvdReply), _cdvd_mmode_end, arg);
}

static void _cdvd_geterror_end(void *p)
{
	struct sbr_common_arg *arg = p;
	int *reply = cdvdReply;

	SBR_RESULT(arg, reply[0]);
}

int sbcall_cdvdgeterror(struct sbr_common_arg *arg)
{
	return sceSifCallRpc(&scmdClient, CD_SCMD_GETERROR, SIF_RPCM_NOWAIT, 0, 0, cdvdReply, sizeof(*cdvdReply),
	    _cdvd_geterror_end, arg);
}

static void _cdvd_gettype_end(void *p)
{
	struct sbr_common_arg *arg = p;
	int *reply = cdvdReply;

	SBR_RESULT(arg, reply[0]);
}

int sbcall_cdvdgettype(struct sbr_common_arg *arg)
{
	return sceSifCallRpc(&scmdClient, CD_SCMD_GETDISKTYPE, SIF_RPCM_NOWAIT, 0, 0, cdvdReply, sizeof(*cdvdReply),
	    _cdvd_gettype_end, arg);
}

static void _cdvd_trayreq_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_cdvd_trayreq_arg *a = arg->arg;
	struct cdvd_reply *reply = (void *)cdvdReply;

	DPRINTF(("cdvd: tray reply %d, count %d\n", reply->result, reply->value.traycount));
	arg->result = reply->result == 1 ? 0 : -1;
	a->traycount = reply->value.traycount;
	arg->func(arg->para, arg->result);
}

int sbcall_cdvdtrayreq(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_trayreq_arg *a = arg->arg;
	u_int *send = cdvdSend;

	send[0] = a->req;
	DPRINTF(("cdvd: tray request %d\n", a->req));
	return sceSifCallRpc(&scmdClient, CD_SCMD_TRAYREQ, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	    sizeof(struct cdvd_reply), _cdvd_trayreq_end, arg);
}

int sbcall_cdvdpowerhook(struct sb_cdvd_powerhook_arg *a)
{
	int flags;
	sb_cdvd_powerhook oldHook;
	void *oldArg;

	DI(flags);
	oldHook = powerHook;
	DPRINTF(("cdvd: old power hook %p\n", oldHook));
	powerHook = a->func;
	a->func = oldHook;
	DPRINTF(("cdvd: new power hook %p\n", powerHook));
	oldArg = powerArg;
	powerArg = a->arg;
	a->arg = oldArg;
	EI(flags);
	return 0;
}

static void install_power_handler(void)
{
	int flags;

	DI(flags);
	if (!powerHandlerInstalled) {
		sceSifAddCmdHandler(CD_POFF_CMD, power_handler, 0);
		powerHandlerInstalled = 1;
		DPRINTF(("cdvd: power handler installed\n"));
	}
	EI(flags);
}

static void power_handler(void *packet, void *data)
{
	if (!powerDisabled && powerHook) {
		powerHook(powerArg);
		DPRINTF(("cdvd: power hook called\n"));
	}
}

static void _cdvd_stream_end(void *p)
{
	struct sbr_common_arg *arg = p;

	arg->func(arg->para, arg->result);
}

static void _cdvd_dastream_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct cdvd_stream *stream = (void *)&cdvdSend[CDVD_PACKET];

	arg->result = cdvdReply[CDVD_PACKET];
	/* Keep the stream result across the S-command that restores digital output. */
	if (stream->command == PS2CDVD_STREAM_STOP
	    && sceSifCallRpc(&scmdClient, CD_SCMD_CTRL_ADOUT, SIF_RPCM_NOWAIT, cdvdSend, sizeof(*cdvdSend), cdvdReply,
	           sizeof(struct cdvd_reply), _cdvd_stream_end, arg)
	        == 0) {
		return;
	}
	arg->func(arg->para, arg->result);
}

int sbcall_cdvddastream(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_dastream_arg *a = arg->arg;
	u_int *send = cdvdSend;
	struct cdvd_stream *stream = (void *)&send[CDVD_PACKET];

	stream->lbn = a->lbn;
	stream->size = a->size;
	stream->buf = a->buf;
	stream->command = a->command;
	stream->mode.trycount = a->rmode->trycount;
	stream->mode.spindlctrl = a->rmode->spindlctrl;
	stream->mode.datapattern = a->rmode->datapattern;

	if (a->command == PS2CDVD_STREAM_INIT) {
		stream->buf = &cdvdReply[CDVD_STREAM_STATUS_WORD];
	}
	if (a->command == PS2CDVD_STREAM_START || a->command == PS2CDVD_STREAM_SEEK) {
		send[0] = CDVD_ADOUT_START;    /* NOTE: bug: never sent, the S-command goes out only on stop */
	}
	if (a->command == PS2CDVD_STREAM_STOP) {
		send[0] = CDVD_ADOUT_STOP;
	}
	return sceSifCallRpc(&ncmdClient, CD_NCMD_STREAM_CDDA, SIF_RPCM_NOWAIT, &cdvdSend[CDVD_PACKET], sizeof(*stream),
	    &cdvdReply[CDVD_PACKET], sizeof(*cdvdReply), _cdvd_dastream_end, arg);
}

static void _cdvd_readsubq_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_cdvd_readsubq_arg *a = arg->arg;
	struct cdvd_reply *reply = (void *)cdvdReply;

	arg->result = reply->result;
	a->stat = reply->value.stat;
	memcpy(a->data, reply + 1, sizeof(a->data));
	arg->func(arg->para, arg->result);
}

int sbcall_cdvdreadsubq(struct sbr_common_arg *arg)
{
	return sceSifCallRpc(&scmdClient, CD_SCMD_READ_SUBQ, SIF_RPCM_NOWAIT, 0, 0, cdvdReply,
	    sizeof(struct cdvd_reply) + CDVD_SUBQ_SIZE, _cdvd_readsubq_end, arg);
}

/* Mode, device and block count occupy successive bytes, low byte first. */
#define CDVD_CONFIG(mode, dev, blk) (((mode) & 0xff) | ((dev) & 0xff) << 8 | ((blk) & 0xff) << 16)

int sbcall_cdvdopenconfig(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_config_arg *a = arg->arg;
	u_int *send = cdvdSend;

	SBR_CHECK(arg, a->blk > 0 && a->blk <= sizeof(cdvdSend) / SB_CDVD_CFG_BLKSIZE && a->dev == SB_CDVD_CFG_OSD);
	send[0] = CDVD_CONFIG(a->mode, a->dev, a->blk);
	configBlocks = a->blk;
	DPRINTF(("cdvd: open config %x\n", send[0]));
	return sceSifCallRpc(&scmdClient, CD_SCMD_OPEN_CONFIG, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	    sizeof(struct cdvd_reply), _cdvd_config_end, arg);
}

static void _cdvd_config_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_cdvd_config_arg *a = arg->arg;
	struct cdvd_reply *reply = (void *)cdvdReply;

	a->stat = reply->value.stat;
	SBR_RESULT(arg, reply->result);
}

int sbcall_cdvdcloseconfig(struct sbr_common_arg *arg)
{
	configBlocks = 0;
	DPRINTF(("cdvd: close config\n"));
	return sceSifCallRpc(&scmdClient, CD_SCMD_CLOSE_CONFIG, SIF_RPCM_NOWAIT, 0, 0, cdvdReply,
	    sizeof(struct cdvd_reply), _cdvd_config_end, arg);
}

int sbcall_cdvdreadconfig(struct sbr_common_arg *arg)
{
	return sceSifCallRpc(&scmdClient, CD_SCMD_READ_CONFIG, SIF_RPCM_NOWAIT, 0, 0, cdvdReply,
	    sizeof(struct cdvd_reply) + sizeof(cdvdSend), _cdvd_readconfig_end, arg);
}

static void _cdvd_readconfig_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_cdvd_config_arg *a = arg->arg;
	struct cdvd_reply *reply = (void *)cdvdReply;

	DPRINTF(("cdvd: read config status %d\n", reply->value.stat));
	a->stat = reply->value.stat;
	memcpy(a->data, reply + 1, configBlocks * SB_CDVD_CFG_BLKSIZE);
	SBR_RESULT(arg, reply->result);
}

int sbcall_cdvdwriteconfig(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_config_arg *a = arg->arg;
	u_int *send = cdvdSend;

	DPRINTF(("cdvd: write config\n"));
	memcpy(send, a->data, configBlocks * SB_CDVD_CFG_BLKSIZE);
	return sceSifCallRpc(&scmdClient, CD_SCMD_WRITE_CONFIG, SIF_RPCM_NOWAIT, send, sizeof(cdvdSend), cdvdReply,
	    sizeof(struct cdvd_reply), _cdvd_config_end, arg);
}

int sbcall_cdvdrcbyctl(struct sbr_common_arg *arg)
{
	struct sbr_cdvd_rcbyctl_arg *a = arg->arg;
	u_int *send = cdvdSend;

	send[0] = a->param;
	return sceSifCallRpc(&scmdClient, CD_SCMD_RC_BYPASS, SIF_RPCM_NOWAIT, send, sizeof(*send), cdvdReply,
	    sizeof(struct cdvd_reply), _cdvd_rcbyctl_end, arg);
}

static void _cdvd_rcbyctl_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_cdvd_rcbyctl_arg *a = arg->arg;
	struct cdvd_reply *reply = (void *)cdvdReply;

	DPRINTF(("cdvd: rcbyctl status %d\n", reply->value.stat));
	a->stat = reply->value.stat;
	SBR_RESULT(arg, reply->result);
}
