/* Sound services for the kernel. The EE accesses the DMA and SPU2 registers
 * directly and calls the sound driver on the IOP for the other operations.
 * The IOP calls back through a second RPC server when a transfer finishes. */

#include <sdr_rpc.h>
#include "sifrpc.h"
#include "sound.h"

#ifdef SOUND_DEBUG
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define SDR_BOUND       0x01
#define SDR_REGISTERED  0x02
#define SDR_CB_READY    0x04

enum {
	REG_NONE,
	REG_S16,
	REG_U16,
	REG_S32,
	REG_U32
};

static int soundState = 0;

/* Each row pairs core 0 with core 1. BTCR and CHCR expose only core 0. */
/* clang-format off */
static struct {
	u_int addr;
	int type;
} soundRegs[] = {
	[SB_SOUND_REG_MADR(0)]   = { 0xbf8010c0, REG_U32 },   { 0xbf801500, REG_U32 },
	[SB_SOUND_REG_BCR(0)]    = { 0xbf8010c4, REG_U16 },   { 0xbf801504, REG_U16 },
	[SB_SOUND_REG_BTCR(0)]   = { 0xbf8010c6, REG_U16 },   {          0, REG_NONE },
	[SB_SOUND_REG_CHCR(0)]   = { 0xbf8010c8, REG_U32 },   {          0, REG_NONE },
	[SB_SOUND_REG_MMIX(0)]   = { 0xbf900198, REG_U16 },   { 0xbf900598, REG_U16 },
	[SB_SOUND_REG_DMAMOD(0)] = { 0xbf9001b0, REG_U16 },   { 0xbf9005b0, REG_U16 },
	[SB_SOUND_REG_MVOLL(0)]  = { 0xbf900760, REG_U16 },   { 0xbf900788, REG_U16 },
	[SB_SOUND_REG_MVOLR(0)]  = { 0xbf900762, REG_U16 },   { 0xbf90078a, REG_U16 },
	[SB_SOUND_REG_EVOLL(0)]  = { 0xbf900764, REG_S16 },   { 0xbf90078c, REG_S16 },
	[SB_SOUND_REG_EVOLR(0)]  = { 0xbf900766, REG_S16 },   { 0xbf90078e, REG_S16 },
	[SB_SOUND_REG_AVOLL(0)]  = { 0xbf900768, REG_S16 },   { 0xbf900790, REG_S16 },
	[SB_SOUND_REG_AVOLR(0)]  = { 0xbf90076a, REG_S16 },   { 0xbf900792, REG_S16 },
	[SB_SOUND_REG_BVOLL(0)]  = { 0xbf90076c, REG_S16 },   { 0xbf900794, REG_S16 },
	[SB_SOUND_REG_BVOLR(0)]  = { 0xbf90076e, REG_S16 },   { 0xbf900796, REG_S16 },
};
/* clang-format on */

#define SDR_MIDI_INIT_ERROR 1

/* SD and ST reserve the first word for an EE address. Effect and MIDI
 * packets use the buffer from the first byte. */
static struct {
	u_int ee_addr;
	union {
		int init_flag;
		struct sbr_sound_coreattr_arg attr;
		struct sbr_sound_trans_arg trans;
		struct sbr_sound_trans_stat_arg status;
		int channel;
		int args[256 - 1];
	} param;
} soundSend __attribute__((aligned(EE_CACHE_LINE)));
static int soundReply[64] __attribute__((aligned(EE_CACHE_LINE)));
static sceSifClientData soundClient;
static sceSifQueueData soundQueue;
static sceSifServeData soundServer;
static struct sdr_event soundEvent __attribute__((aligned(EE_CACHE_LINE)));
static sb_sound_trans_callback transCallback0;
static void *transData0;
static sb_sound_trans_callback transCallback1;
static void *transData1;
static u_int streamAddr;        /* sequence buffer on the IOP */

static int _sound_bind_end(void *p);
static void _sound_init_end(void *p);
static void _sound_cb_init_end(void *p);
static void _sound_end(void *p);
static void _sound_request(void *p);
static void *_sound_callback(u_int fno, void *buff, int size);

int sbcall_soundinit(struct sbr_common_arg *arg)
{
	int ret;

	if (!(soundState & SDR_BOUND)) {
		DPRINTF(("sound: binding\n"));
		ret = sceSifBindRpc(&soundClient, SDR_SERVER, SIF_RPCM_NOWAIT, (sceSifEndFunc)_sound_bind_end, arg);
	} else {
		ret = _sound_bind_end(arg);
	}
	return ret;
}

/* When called back by the bind, report errors through the kernel's end
 * function. On later calls the kernel gets the RPC status directly. */
static int _sound_bind_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_sound_init_arg *a = arg->arg;
	int fromBind;
	int ret;

	fromBind = 0;
	DPRINTF(("sound: init flag %d\n", a->flag));

	if (!(soundState & SDR_BOUND)) {
		fromBind = 1;
		if (!soundClient.serve) {
			SBR_RESULT(arg, -2);
			return 0;
		}
		soundState |= SDR_BOUND;
	}
	if (!(soundState & SDR_REGISTERED)) {
		sceSifSetRpcQueue(&soundQueue, _sound_request, 0);
		sceSifRegisterRpc(&soundServer, SDR_CB_SERVER, _sound_callback, &soundEvent, 0, 0, &soundQueue);
		soundState |= SDR_REGISTERED;
	}
	soundSend.ee_addr = (u_int)soundReply;
	soundSend.param.init_flag = a->flag;
	ret = sceSifCallRpc(&soundClient, SDR_SD_INIT, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE, soundReply,
	    SDR_REPLY_SIZE, _sound_init_end, arg);
	if (fromBind) {
		if (ret < 0) {
			if (ret == -SIF_RPCE_SENDP) {
				arg->result = -1;
			} else {
				arg->result = -2;
			}
			arg->func(arg->para, arg->result);
		}
		return 0;
	}
	return ret;
}

static void _sound_init_end(void *p)
{
	struct sbr_common_arg *arg = p;

	DPRINTF(("sound: SdInit returned %d\n", soundReply[0]));
	if (soundReply[0]) {
		SBR_RESULT(arg, -2);
		return;
	}
	if (soundState & SDR_CB_READY) {
		SBR_RESULT(arg, 0);
		return;
	}
	if (sceSifCallRpc(&soundClient, SDR_CB_INIT, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE, soundReply,
	        SDR_REPLY_SIZE, _sound_cb_init_end, arg)
	    < 0) {
		SBR_RESULT(arg, -2);
	}
}

static void _sound_cb_init_end(void *p)
{
	struct sbr_common_arg *arg = p;

	soundState |= SDR_CB_READY;
	SBR_RESULT(arg, 0);
}

/* Ends playback with a hot initialization, keeping the RPC binding. */
int sbcall_soundend(struct sbr_common_arg *arg)
{
	soundSend.ee_addr = (u_int)soundReply;
	soundSend.param.init_flag = SB_SOUND_INIT_HOT;
	return sceSifCallRpc(&soundClient, SDR_SD_INIT, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE, soundReply,
	    SDR_REPLY_SIZE, _sound_end, arg);
}

static void _sound_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, soundReply[0]);
}

int sbcall_soundgreg(struct sb_sound_reg_arg *arg)
{
	u_int idx = arg->idx;

	if (idx >= sizeof(soundRegs) / sizeof(soundRegs[0]) || soundRegs[idx].type == REG_NONE) {
		return -1;
	}
	switch (soundRegs[idx].type) {
	case REG_S16:
		arg->data = (short)*(volatile u_short *)soundRegs[idx].addr;
		break;
	case REG_U16:
		arg->data = *(volatile u_short *)soundRegs[idx].addr;
		break;
	case REG_S32:
		arg->data = *(volatile int *)soundRegs[idx].addr;
		break;
	case REG_U32:
		arg->data = *(volatile u_int *)soundRegs[idx].addr;
		break;
	default:
		return -1;
	}
	return 0;
}

int sbcall_soundsreg(struct sb_sound_reg_arg *arg)
{
	u_int idx = arg->idx;

	if (idx >= sizeof(soundRegs) / sizeof(soundRegs[0]) || soundRegs[idx].type == REG_NONE) {
		return -1;
	}
	switch (soundRegs[idx].type) {
	case REG_S16:
		*(volatile short *)soundRegs[idx].addr = arg->data;
		break;
	case REG_U16:
		*(volatile u_short *)soundRegs[idx].addr = arg->data;
		break;
	case REG_S32:
		*(volatile int *)soundRegs[idx].addr = arg->data;
		break;
	case REG_U32:
		*(volatile u_int *)soundRegs[idx].addr = arg->data;
		break;
	default:
		return -1;
	}
	return 0;
}

static void _sound_gcoreattr_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_sound_coreattr_arg *a = arg->arg;

	a->data = soundReply[0];
	SBR_RESULT(arg, 0);
}

int sbcall_soundgcoreattr(struct sbr_common_arg *arg)
{
	struct sbr_sound_coreattr_arg *a = arg->arg;

	soundSend.param.attr.idx = a->idx;
	return sceSifCallRpc(&soundClient, SDR_SD_GET_CORE_ATTR, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE,
	    soundReply, SDR_REPLY_SIZE, _sound_gcoreattr_end, arg);
}

static void _sound_scoreattr_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, 0);
}

int sbcall_soundscoreattr(struct sbr_common_arg *arg)
{
	struct sbr_sound_coreattr_arg *a = arg->arg;

	soundSend.param.attr.idx = a->idx;
	soundSend.param.attr.data = a->data;
	if (a->idx == SB_SOUND_CA_SPDIF_MODE) {
		soundSend.param.attr.data |= SD_SPDIF_COPY_PROHIBIT;
	}
	return sceSifCallRpc(&soundClient, SDR_SD_SET_CORE_ATTR, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE,
	    soundReply, SDR_REPLY_SIZE, _sound_scoreattr_end, arg);
}

static void _sound_trans_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, soundReply[0]);
}

int sbcall_soundtrans(struct sbr_common_arg *arg)
{
	struct sbr_sound_trans_arg *a = arg->arg;

	soundSend.param.trans.channel = a->channel;
	soundSend.param.trans.mode = a->mode;
	soundSend.param.trans.addr = a->addr;
	soundSend.param.trans.size = a->size;
	soundSend.param.trans.start_addr = a->start_addr;
	return sceSifCallRpc(&soundClient, SDR_SD_BLOCK_TRANS, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE, soundReply,
	    SDR_REPLY_SIZE, _sound_trans_end, arg);
}

static void _sound_transstat_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, soundReply[0]);
}

int sbcall_soundtransstat(struct sbr_common_arg *arg)
{
	struct sbr_sound_trans_stat_arg *a = arg->arg;

	soundSend.param.status.channel = a->channel;
	soundSend.param.status.flag = a->flag;
	return sceSifCallRpc(&soundClient, SDR_SD_BLOCK_TRANS_STATUS, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE,
	    soundReply, SDR_REPLY_SIZE, _sound_transstat_end, arg);
}

static void _sound_transcallback_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, soundReply[0]);
}

int sbcall_soundtranscallback(struct sbr_common_arg *arg)
{
	struct sbr_sound_trans_callback_arg *a = arg->arg;

	switch (a->channel) {
	case 0:
		DPRINTF(("sound: set channel 0 callback\n"));
		a->oldfunc = transCallback0;
		a->olddata = transData0;
		transCallback0 = a->func;
		transData0 = a->data;
		break;
	case 1:
		DPRINTF(("sound: set channel 1 callback\n"));
		a->oldfunc = transCallback1;
		a->olddata = transData1;
		transCallback1 = a->func;
		transData1 = a->data;
		break;
	default:
		return -1;
	}
	soundSend.param.channel = a->channel;
	return sceSifCallRpc(&soundClient, SDR_SD_SET_TRANS_INTR_HANDLER, SIF_RPCM_NOWAIT, &soundSend, SDR_PACKET_SIZE,
	    soundReply, SDR_REPLY_SIZE, _sound_transcallback_end, arg);
}

static void _sound_remote_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_sound_remote_arg *a = arg->arg;

	switch (a->command) {
	case SDR_SD_GET_EFFECT_ATTR:
		/* The second argument is the destination of the effect parameters. */
		memcpy((void *)a->args[1], soundReply, SDR_EFFECT_SIZE);
		arg->result = 0;
		break;
	case SDR_MIDI_INIT:
		if (soundReply[0] == SDR_MIDI_INIT_ERROR) {
			arg->result = SDR_MIDI_INIT_ERROR;
		} else {
			streamAddr = soundReply[0];
			arg->result = 0;
		}
		break;
	default:
		arg->result = soundReply[0];
		break;
	}
	arg->func(arg->para, arg->result);
}

int sbcall_soundremote(struct sbr_common_arg *arg)
{
	struct sbr_sound_remote_arg *a = arg->arg;
	int command = a->command;
	int ssize = SDR_PACKET_SIZE;
	int rsize = SDR_REPLY_SIZE;
	sceSifDmaData dma;

	switch (command) {
	case SDR_ST_QUIT:
	case SDR_ST_VAB_OPEN:
	case SDR_ST_VAB_OPEN_FAKE_BODY:
	case SDR_ST_BGM_OPEN:
	case SDR_ST_DMA_WRITE:
	case SDR_ST_DMA_READ:
	case SDR_SD_GET_SWITCH:
	case SDR_ST_SET_REVERB_TYPE:
	case SDR_ST_SET_BGM_TEMPO:
	case SDR_SD_GET_CORE_ATTR:
	case SDR_ST_SET_BGM_VOL:
	case SDR_ST_SET_TICK_MODE:
	case SDR_ST_SET_REVERB_DEPTH:
	case SDR_ST_INIT:
	case SDR_ST_SET_MASTER_VOL:
	case SDR_SD_PITCH2NOTE:
	case SDR_ST_SET_TH_INTR_START:
	case SDR_SD_SET_CORE_ATTR:
	case SDR_SD_SET_SWITCH:
	case SDR_SD_SET_PARAM:
	case SDR_ST_SET_REVERB_FEEDBACK:
	case SDR_SD_GET_ADDR:
	case SDR_ST_BGM_STOP:
	case SDR_ST_SET_TH_INTR_END:
	case SDR_SD_SET_ADDR:
	case SDR_ST_VAB_CLOSE:
	case SDR_ST_BGM_PLAY:
	case SDR_SD_CLEAR_EFFECT_WORK_AREA:
	case SDR_ST_GET_BGM_TEMPO:
	case SDR_SD_CHANGE_THREAD_PRIORITY:
	case SDR_ST_GET_SLOT_STATUS:
	case SDR_SD_NOTE2PITCH:
	case SDR_SD_GET_PARAM:
	case SDR_ST_SET_SE_VOL:
	case SDR_ST_SET_SB_CLEAR:
	case SDR_ST_SE_PLAY:
	case SDR_ST_BGM_CLOSE:
	case SDR_ST_VAB_OPEN_COMPLETED:
	case SDR_ST_SET_REVERB_DELAYTIME:
	case SDR_ST_SET_EFFECT_ENABLE:
	case SDR_ST_SET_SPDIF_MODE:
		/* Only the first packet of the argument copy crosses the SIF. */
		soundSend.ee_addr = (u_int)&soundSend;
		memcpy(soundSend.param.args, a->args, sizeof(a->args));
		break;
	case SDR_SD_SET_EFFECT_ATTR:
		memcpy(&soundSend, &a->args[1], SDR_EFFECT_SIZE);
		command = a->command | a->args[0];
		ssize = SDR_PACKET_SIZE;  /* redundant as written */
		break;
	case SDR_SD_GET_EFFECT_ATTR:
		command = a->command | a->args[0];
		ssize = 0;
		rsize = SDR_PACKET_SIZE;
		break;
	case SDR_MIDI_START:
	case SDR_MIDI_INIT:
	case SDR_MIDI_STOP:
	case SDR_MIDI_SEEK:
	case SDR_MIDI_SETSQ:
	case SDR_MIDI_GETSTATUS:
	case SDR_MIDI_EXIT:
		memcpy(&soundSend, a->args, SDR_PACKET_SIZE);
		break;
	case SDR_MIDI_SETATTR:
	case SDR_MIDI_SETVOL:
		memcpy(&soundSend, &a->args[1], SDR_PACKET_SIZE);
		command = a->command | a->args[0];
		break;
	case SDR_MIDI_TRANSBD:
		memcpy(&soundSend, &a->args[1], SDR_PACKET_SIZE);
		ssize = SDR_PACKET_SIZE;  /* redundant as written */
		break;
	case SDR_MIDI_SETHD:
		memcpy(&soundSend, &a->args[1], SDR_PACKET_SIZE);
		command = a->command | a->args[0];
		ssize = SDR_PACKET_SIZE;  /* redundant as written */
		break;
	case SDR_MIDI_SENDSQSTREAM:
		/* Sequence blocks go straight to the buffer returned by MIDI_INIT. */
		memcpy(&soundSend, a->args, SDR_STREAM_SIZE);
		sceSifWriteBackDCache(&soundSend, SDR_STREAM_SIZE);
		dma.data = (u_int)&soundSend;
		dma.addr = streamAddr;
		dma.size = SDR_STREAM_SIZE;
		dma.mode = 0;
		if (!sceSifSetDma(&dma, 1)) {
			return -2;
		}
		SBR_RESULT(arg, 0);
		return 0;
	default:
		SBR_RESULT(arg, -1);
		return 0;
	}
	return sceSifCallRpc(&soundClient, command, SIF_RPCM_NOWAIT, &soundSend, ssize, soundReply, rsize,
	    _sound_remote_end, arg);
}

static void _sound_request(void *p)
{
	sceSifServeData *req = sceSifGetNextRequest(&soundQueue);

	if (!req) {
		DPRINTF(("sound: empty callback queue\n"));
		return;
	}
	sceSifExecRequest(req);
}

static void *_sound_callback(u_int fno, void *buff, int size)
{
	switch (((struct sdr_event *)buff)->mode) {
	case SDR_EVENT_DMA0:
		if (transCallback0) {
			transCallback0(transData0, 0);
		} else {
			DPRINTF(("sound: no callback for channel 0\n"));
		}
		break;
	case SDR_EVENT_DMA1:
		if (transCallback1) {
			transCallback1(transData1, 1);
		} else {
			DPRINTF(("sound: no callback for channel 1\n"));
		}
		break;
	}
	return 0;
}
