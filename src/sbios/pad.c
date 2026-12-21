/*
 * SBIOS calls 80 to 95. PADMAN sends two alternating frames per slot by DMA.
 * The kernel supplies an end function for asynchronous calls.
 */

#include "sifrpc.h"
#include "pad.h"

#ifdef PAD_DEBUG
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define PAD_NPORTS              2
#define PAD_NSLOTS              4
#define PAD_ACT_SIZE            6

#define MODE_CONFIG_QUERY_PAD   1
#define MODE_CONFIG_READY       2
#define PAD_ID_CONFIG           0xf3
#define TASK_UPDATE_PAD         1

/* PADMAN prepends six bits to the pressure button selection. */
#define PAD_PRESS_BUTTONS       0xfff
#define PAD_BUTTON_MASK         ((PAD_PRESS_BUTTONS << 6) | 0x3f)

/* One frame from PADMAN. */
typedef struct {
	u_char data[32];
	u_char act_direct[8];
	u_char act_align[8];
	u_char act_data[4][4];
	u_char comb_data[4][4];
	u_short mode_table[4];
	int frame;
	int retries;
	int length;
	u_char mode_config;
	u_char mode_cur_id;
	u_char model;
	u_char data_ready;
	u_char nr_modes;
	u_char mode_cur_offs;
	u_char nr_acts;
	u_char nr_combs;
	u_char button_info_set;
	u_char mode;
	u_char lock;
	u_char act_dir_size;
	u_char state;
	u_char req_state;
	u_char current_task;
	u_char run_task;
	u_char stat70bit;
	u_char button_info[4];
	u_char button_mask[4];
	u_char unused_7d[3];        /* unused, but part of the layout */
} tPadDma;

/* PADMAN reads the newer of the two actuator blocks on the IOP. */
struct pad_act {
	u_int count;
	u_int valid;
	u_int size;
	u_char data[20];
};

struct pad_slot {
	tPadDma *data;              /* the two frame buffers */
	struct pad_act *act;        /* actuator block sent by DMA */
	struct pad_act *iop_act;    /* its address on the IOP */
	u_int dma_id;
	int open;
	int unused_14;              /* unused, but part of the layout */
	int unused_18;              /* unused, but part of the layout */
};

#define PAD_SERVER1     0x80000100
#define PAD_SERVER2     0x80000101

enum {
	PAD_RPC_OPEN = 1,
	PAD_RPC_SET_MAIN_MODE = 6,
	PAD_RPC_SET_ACT_ALIGN = 8,
	PAD_RPC_SET_BUTTON_INFO = 10,
	PAD_RPC_CLOSE = 14,
	PAD_RPC_END = 15,
	PAD_RPC_INIT = 16,
};

#define scePadStateExecCmd  5
#define scePadStateStable   6
#define scePadStateClosed   99

#define scePadReqStateBusy  2

/* the frame buffers of a port, in quadwords */
#define scePadDmaBufferMax  16

#define InfoModeCurID     1
#define InfoModeCurExID   2
#define InfoModeCurExOffs 3
#define InfoModeIdTable   4

#define InfoActFunc  1
#define InfoActSub   2
#define InfoActSize  3
#define InfoActCurr  4

/* The position of the result in PADMAN's reply depends on the command. */
struct pad_packet {
	int command;
	int port;
	int slot;
	union {
		struct {
			int result;
			union {
				void *addr;
				int wait;
			} u;
			struct pad_act *iop_act;
		} port_op;
		struct {
			int offs;
			int lock;
			int result;
		} mode;
		struct {
			u_char data[PAD_ACT_SIZE];
			int result;
		} align;
		struct {
			int info;
			int result;
		} button;
	} args;
	u_char unused_18[104];      /* unused, but part of the layout */
};

#define PAD_CALL(pkt, end, arg) \
    sceSifCallRpc(&padsif[0], 1, SIF_RPCM_NOWAIT, pkt, sizeof(*(pkt)), pkt, sizeof(*(pkt)), end, arg)

enum {
	PAD_UNBOUND,
	PAD_BOUND_MAIN,
	PAD_BOUND_BOTH,
};

static int isInit = PAD_UNBOUND;
static int isWarning = 1;
static sceSifClientData padsif[2];
static struct pad_slot PadInfo[PAD_NPORTS][PAD_NSLOTS];
static struct pad_act dma_iop_data[PAD_NPORTS][PAD_NSLOTS][2] __attribute__((aligned(EE_CACHE_LINE)));
static struct pad_packet buffer __attribute__((aligned(EE_CACHE_LINE)));

static void _padinit_end(void *p);
static int scePadInit2(struct sbr_common_arg *arg);
static void _padinit2_end(void *p);
static void _padend_end(void *p);
static void _portopen_end(void *p);
static void _portclose_end(void *p);
static void _setmainmode_end(void *p);
static void _setactalign_end(void *p);
static void _setbuttoninfo_end(void *p);

/* Sends the actuator block of a port to padman, unless the last one is still in flight. */
static int _send_to_iop(int port, int slot)
{
	sceSifDmaData dma[16];
	struct pad_act *act;
	u_int addr;
	u_int id;

	act = PadInfo[port][slot].act;
	if (sceSifDmaStat(PadInfo[port][slot].dma_id) >= 0) {
		if (isWarning) {
			DPRINTF(("libpad: sceSifSetDma faild\n"));
		}
		return -1;
	}
	act->count++;
	addr = (u_int)PadInfo[port][slot].iop_act + (act->count & 1) * sizeof(*act);
	sceSifWriteBackDCache(act, sizeof(*act));
	dma[0].addr = addr;
	dma[0].data = (u_int)act;
	dma[0].size = sizeof(*act);
	dma[0].mode = 0;
	id = sceSifSetDma(dma, 1);
	if (id == 0) {
		if (isWarning) {
			DPRINTF(("libpad: sceSifSetDma faild\n"));
		}
		return -1;
	}
	PadInfo[port][slot].dma_id = id;
	return 0;
}

/* Binds one server per call, then initializes PADMAN. */
int sbcall_padinit(struct sbr_common_arg *arg)
{
	DPRINTF(("sbcall_padinit: isInit %d\n", isInit));
	switch (isInit) {
	case PAD_UNBOUND:
		memset(padsif, 0, sizeof(padsif));
		return sceSifBindRpc(&padsif[0], PAD_SERVER1, SIF_RPCM_NOWAIT, _padinit_end, arg);
	case PAD_BOUND_MAIN:
		return sceSifBindRpc(&padsif[1], PAD_SERVER2, SIF_RPCM_NOWAIT, _padinit_end, arg);
	case PAD_BOUND_BOTH:
		return scePadInit2(arg);
	}
	return -1;
}

/* Reports 0 for another call after binding, -1 if the server is absent. */
static void _padinit_end(void *p)
{
	struct sbr_common_arg *arg = p;
	int result = 0;

	switch (isInit) {
	case PAD_UNBOUND:
		if (padsif[0].serve) {
			isInit = PAD_BOUND_MAIN;
		} else {
			result = -1;
		}
		break;
	case PAD_BOUND_MAIN:
		if (padsif[1].serve) {
			isInit = PAD_BOUND_BOTH;
		} else {
			result = -1;
		}
		break;
	}
	SBR_RESULT(arg, result);
}

static int scePadInit2(struct sbr_common_arg *arg)
{
	int i;

	for (i = 0; i < PAD_NSLOTS; i++) {
		PadInfo[0][i].open = 0;
		PadInfo[0][i].unused_18 = 0;
		PadInfo[0][i].unused_14 = 0;
		PadInfo[1][i].open = 0;
		PadInfo[1][i].unused_18 = 0;
		PadInfo[1][i].unused_14 = 0;
	}
	buffer.command = PAD_RPC_INIT;
	buffer.args.port_op.u.addr = 0;
	return PAD_CALL(&buffer, _padinit2_end, arg);
}

static void _padinit2_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, buffer.args.port_op.result);
}

int sbcall_padend(struct sbr_common_arg *arg)
{
	buffer.command = PAD_RPC_END;
	return PAD_CALL(&buffer, _padend_end, arg);
}

static void _padend_end(void *p)
{
	struct sbr_common_arg *arg = p;

	if (buffer.args.port_op.result == 1) {
		isInit = PAD_UNBOUND;
	}
	SBR_RESULT(arg, buffer.args.port_op.result);
}

int sbcall_padportopen(struct sbr_common_arg *arg)
{
	struct sbr_pad_portopen_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	void *addr = a->addr;
	tPadDma *data;
	int i;

	if ((u_int)addr & (EE_CACHE_LINE - 1)) {
		if (isWarning) {
			DPRINTF(("libpad: buffer addr is not 64 byte align. %08x\n", addr));
		}
		SBR_RESULT(arg, 0);
		return 0;
	}
	if (PadInfo[port][slot].open == 1) {
		if (isWarning) {
			DPRINTF(("libpad: pad port is already open [%d][%d]\n", port, slot));
		}
		SBR_RESULT(arg, 0);
		return 0;
	}
	data = (tPadDma *)addr;
	for (i = 0; i < 2; data++, i++) {
		data->frame = 0;
		data->state = scePadStateExecCmd;
		data->req_state = scePadReqStateBusy;
		data->data_ready = 0;
		memset(data->data, 0xff, sizeof(data->data));
		data->length = 0;
	}
	buffer.command = PAD_RPC_OPEN;
	buffer.port = port;
	buffer.slot = slot;
	buffer.args.port_op.u.addr = addr;
	return PAD_CALL(&buffer, _portopen_end, arg);
}

static void _portopen_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_pad_portopen_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	void *addr = a->addr;
	struct pad_packet *pkt = &buffer;

	PadInfo[port][slot].open = 1;
	PadInfo[port][slot].data = (tPadDma *)addr;
	PadInfo[port][slot].iop_act = pkt->args.port_op.iop_act;
	PadInfo[port][slot].act = dma_iop_data[port][slot];
	PadInfo[port][slot].act->count = 0;
	PadInfo[port][slot].dma_id = 0;
	SBR_RESULT(arg, pkt->args.port_op.result);
}

int sbcall_padportclose(struct sbr_common_arg *arg)
{
	struct sbr_pad_portclose_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;

	if (!PadInfo[port][slot].open) {
		SBR_RESULT(arg, 0);
		return 0;
	}
	buffer.command = PAD_RPC_CLOSE;
	buffer.port = port;
	buffer.slot = slot;
	buffer.args.port_op.u.wait = 1;
	return PAD_CALL(&buffer, _portclose_end, arg);
}

static void _portclose_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_pad_portclose_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	struct pad_packet *pkt = &buffer;

	PadInfo[port][slot].open = 0;
	SBR_RESULT(arg, pkt->args.port_op.result);
}

/* Returns the more recent of the two DMA frames. */
static tPadDma *scePadGetDmaStr(int port, int slot)
{
	tPadDma *data = PadInfo[port][slot].data;
	int cur;

	sceSifWriteBackDCache(data, scePadDmaBufferMax * sizeof(u_long128));
	cur = data[0].frame < data[1].frame;
	return &data[cur];
}

int sbcall_padread(struct sb_pad_read_arg *arg)
{
	int port = arg->port;
	int slot = arg->slot;
	u_char *rdata = arg->rdata;
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	memcpy(rdata, data->data, data->length);
	return data->length;
}

int sbcall_padgetstate(struct sb_pad_getstate_arg *arg)
{
	tPadDma *data;

	if (!PadInfo[arg->port][arg->slot].open) {
		return scePadStateClosed;
	}
	data = scePadGetDmaStr(arg->port, arg->slot);
	if (data->state == scePadStateStable) {
		if (data->req_state == scePadReqStateBusy) {
			return scePadStateExecCmd;
		}
	}
	return data->state;
}

static int scePadSetReqState(int port, int slot, int state)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	scePadGetDmaStr(port, slot)->req_state = state;
	return 1;
}

int sbcall_padgetreqstate(struct sb_pad_getreqstate_arg *arg)
{
	if (!PadInfo[arg->port][arg->slot].open) {
		return 0;
	}
	return scePadGetDmaStr(arg->port, arg->slot)->req_state;
}

int sbcall_padinfoact(struct sb_pad_infoact_arg *arg)
{
	int actno = arg->actno;
	int term = arg->term;
	tPadDma *data;

	if (!PadInfo[arg->port][arg->slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(arg->port, arg->slot);
	if (data->current_task != TASK_UPDATE_PAD) {
		return 0;
	}
	if (data->mode_config < MODE_CONFIG_READY) {
		return 0;
	}
	if (actno >= data->nr_acts) {
		return 0;
	}
	if (actno == -1) {
		return data->nr_acts;
	}
	switch (term) {
	case InfoActFunc:
		return data->act_data[actno][0];
	case InfoActSub:
		return data->act_data[actno][1];
	case InfoActSize:
		return data->act_data[actno][2];
	case InfoActCurr:
		return data->act_data[actno][3];
	}
	return 0;
}

int sbcall_padinfocomb(struct sb_pad_infocomb_arg *arg)
{
	int listno = arg->listno;
	int offs = arg->offs;
	tPadDma *data;

	if (!PadInfo[arg->port][arg->slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(arg->port, arg->slot);
	if (data->current_task != TASK_UPDATE_PAD) {
		return 0;
	}
	if (data->mode_config < MODE_CONFIG_READY) {
		return 0;
	}
	if (listno == -1) {
		return data->nr_combs;
	}
	if (listno >= data->nr_combs) {
		return 0;
	}
	switch (offs) {
	case -1:
		return data->comb_data[listno][0];
	case 0:
		return data->comb_data[listno][1];
	case 1:
		return data->comb_data[listno][2];
	case 2:
		return data->comb_data[listno][3];
	}
	return 0;
}

int sbcall_padinfomode(struct sb_pad_infomode_arg *arg)
{
	int term = arg->term;
	int offs = arg->offs;
	tPadDma *data;

	if (!PadInfo[arg->port][arg->slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(arg->port, arg->slot);
	if (data->current_task != TASK_UPDATE_PAD) {
		return 0;
	}
	if (data->req_state == scePadReqStateBusy) {
		return 0;
	}
	switch (term) {
	case InfoModeCurID:
		if (data->mode_cur_id == PAD_ID_CONFIG) {
			return 0;
		}
		return data->mode_cur_id >> 4;
	case InfoModeCurExID:
		if (data->mode_config == MODE_CONFIG_QUERY_PAD) {
			return 0;
		}
		return data->mode_table[data->mode_cur_offs];
	case InfoModeCurExOffs:
		if (data->mode_config == MODE_CONFIG_QUERY_PAD) {
			return 0;
		}
		return data->mode_cur_offs;
	case InfoModeIdTable:
		if (data->mode_config == MODE_CONFIG_QUERY_PAD) {
			return 0;
		}
		if (offs == -1) {
			return data->nr_modes;
		}
		if (offs < data->nr_modes) {
			return data->mode_table[offs];
		}
		return 0;
	}
	return 0;
}

int sbcall_padsetmainmode(struct sbr_common_arg *arg)
{
	struct sbr_pad_setmainmode_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	int offs = a->offs;
	int lock = a->lock;

	buffer.command = PAD_RPC_SET_MAIN_MODE;
	buffer.port = port;
	buffer.slot = slot;
	buffer.args.mode.offs = offs;
	buffer.args.mode.lock = lock;
	return PAD_CALL(&buffer, _setmainmode_end, arg);
}

static void _setmainmode_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_pad_setmainmode_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	struct pad_packet *pkt = &buffer;

	if (pkt->args.mode.result == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	SBR_RESULT(arg, pkt->args.mode.result);
}

int sbcall_padsetactdirect(struct sbr_common_arg *arg)
{
	struct sbr_pad_setactdirect_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	const u_char *data = a->data;
	struct pad_act *act;
	u_char *q;
	int i;
	int ret;

	if (scePadGetDmaStr(port, slot)->current_task != TASK_UPDATE_PAD) {
		SBR_RESULT(arg, 0);
		return 0;
	}
	act = PadInfo[port][slot].act;
	q = act->data;
	for (i = 0; i < PAD_ACT_SIZE; i++) {
		q[i] = data[i];
	}
	act->size = PAD_ACT_SIZE;
	act->valid = 1;
	ret = _send_to_iop(port, slot);
	SBR_RESULT(arg, ret == 0);
	return 0;
}

int sbcall_padsetactalign(struct sbr_common_arg *arg)
{
	struct sbr_pad_setactalign_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	const u_char *data = a->data;
	struct pad_packet *pkt = &buffer;
	u_char *q;
	int i;

	pkt->command = PAD_RPC_SET_ACT_ALIGN;
	pkt->port = port;
	pkt->slot = slot;
	for (i = 0, q = pkt->args.align.data; i < PAD_ACT_SIZE; i++) {
		q[i] = data[i];
	}
	return PAD_CALL(pkt, _setactalign_end, arg);
}

static void _setactalign_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_pad_setactalign_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	struct pad_packet *pkt = &buffer;

	if (pkt->args.align.result == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	SBR_RESULT(arg, pkt->args.align.result);
}

int sbcall_padinfopressmode(struct sbr_common_arg *arg)
{
	struct sbr_pad_pressmode_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	tPadDma *data;
	u_int mask;

	if (!PadInfo[port][slot].open) {
		SBR_RESULT(arg, 0);
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	if (data->current_task != TASK_UPDATE_PAD) {
		SBR_RESULT(arg, 0);
		return 0;
	}
	if (data->mode_config < MODE_CONFIG_READY || data->model < 2) {
		SBR_RESULT(arg, 0);
		return 0;
	}
	mask = (u_int)data->button_mask[0] + ((u_int)data->button_mask[1] << 8) + ((u_int)data->button_mask[2] << 16)
	    + ((u_int)data->button_mask[3] << 24);
	SBR_RESULT(arg, mask == PAD_BUTTON_MASK);
	return 0;
}

static int scePadSetButtonInfo(struct sbr_common_arg *arg, int info)
{
	struct sbr_pad_pressmode_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;

	buffer.command = PAD_RPC_SET_BUTTON_INFO;
	buffer.port = port;
	buffer.slot = slot;
	buffer.args.button.info = info;
	return PAD_CALL(&buffer, _setbuttoninfo_end, arg);
}

static void _setbuttoninfo_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_pad_pressmode_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	struct pad_packet *pkt = &buffer;

	if (pkt->args.button.result == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	SBR_RESULT(arg, pkt->args.button.result);
}

int sbcall_padenterpressmode(struct sbr_common_arg *arg)
{
	struct sbr_pad_pressmode_arg *a = arg->arg;

	if (!PadInfo[a->port][a->slot].open) {
		SBR_RESULT(arg, 0);
		return 0;
	}
	return scePadSetButtonInfo(arg, PAD_PRESS_BUTTONS);
}

int sbcall_padexitpressmode(struct sbr_common_arg *arg)
{
	struct sbr_pad_pressmode_arg *a = arg->arg;

	if (!PadInfo[a->port][a->slot].open) {
		return 0;  /* NOTE: bug: the caller gets no completion callback */
	}
	return scePadSetButtonInfo(arg, 0);
}
