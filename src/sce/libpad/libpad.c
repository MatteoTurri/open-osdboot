/* libpad 2300: controllers, through the padman RPC server and the frames it
 * transfers by DMA into the buffers given to scePadPortOpen. */

#include <stdio.h>
#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <libpad.h>

#define PAD_NPORTS              2
#define PAD_NSLOTS              4
#define PAD_ACT_SIZE            6

#define PAD_BIND_DELAY          0x10000
#define PAD_AREA_ALIGN          64
#define PAD_FRAME_SIZE          128
#define PAD_PRESS_COUNT         12

#define MODE_CONFIG_QUERY_PAD   1
#define MODE_CONFIG_READY       2
#define PAD_ID_CONFIG           0xf3
#define PAD_BUTTON_MASK_MODEL   2
#define TASK_UPDATE_PAD         1

/* PADMAN prepends six bits to the pressure button selection. */
#define PAD_PRESS_BUTTONS       ((1 << PAD_PRESS_COUNT) - 1)
#define PAD_BUTTON_MASK         ((PAD_PRESS_BUTTONS << 6) | 0x3f)

/* PADMAN alternates between two frames per slot. */
typedef struct {
	u_char data[32];            /* button report */
	u_char act_direct[8];
	u_char act_align[8];
	u_char act_data[4][4];      /* function, subtype, size and current per actuator */
	u_char comb_data[4][4];     /* count and up to three actuator numbers */
	u_short mode_table[4];
	int frame;
	int retries;
	int length;                 /* bytes of button data */
	u_char mode_config;
	u_char mode_cur_id;         /* high nibble identifies the controller type */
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
	u_char ok;                  /* current task on the IOP */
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

/* only the major version must agree with PADMAN */
#define PAD_VERSION_MAJOR   4
#define PAD_VERSION_MINOR   0

enum {
	PAD_RPC_OPEN = 1,
	PAD_RPC_SET_MAIN_MODE = 6,
	PAD_RPC_SET_ACT_ALIGN = 8,
	PAD_RPC_SET_BUTTON_INFO = 10,
	PAD_RPC_SET_VREF_PARAM = 11,
	PAD_RPC_GET_PORT_MAX = 12,
	PAD_RPC_GET_SLOT_MAX = 13,
	PAD_RPC_CLOSE = 14,
	PAD_RPC_END = 15,
	PAD_RPC_INIT = 16,
	PAD_RPC_GET_MOD_VERSION = 18,
	PAD_RPC_SET_WARNING_LEVEL = 20,
};

/* Word offsets in the RPC buffer. Some commands return their result after the arguments. */
enum {
	PAD_COMMAND = 0,
	PAD_PORT = 1,
	PAD_SLOT = 2,
	PAD_RESULT = 3,

	PAD_EE_ADDR = 4,
	PAD_OPEN_IOP_ACT = 5,
	PAD_CLOSE_WAIT = 4,

	PAD_MODE_OFFS = 3,
	PAD_MODE_LOCK = 4,
	PAD_MODE_RESULT = 5,
	PAD_ALIGN_DATA = 3,
	PAD_ALIGN_RESULT = 5,
	PAD_BUTTON_INFO = 3,
	PAD_BUTTON_RESULT = 4,
	PAD_VREF_DATA = 3,
	PAD_VREF_RESULT = 7,

	PAD_WARNING_LEVEL = 1,
	PAD_WARNING_RESULT = 2,
};

/* The main server dispatches on the command in the first word. */
#define PAD_CALL(pkt) \
    sceSifCallRpc(&padsif[0], 1, 0, pkt, sizeof(buffer), pkt, sizeof(buffer), 0, 0)

static char __ps2_libinfo__[16] = "PsIIlibpad  2300";

static int isInit = 0; /* unused, but part of the layout */
static int isWarning = 1;
static sceSifClientData padsif[2] __attribute__((aligned(64)));
static struct pad_slot PadInfo[PAD_NPORTS][PAD_NSLOTS];
static struct pad_act dma_iop_data[PAD_NPORTS][PAD_NSLOTS][2] __attribute__((aligned(64)));
static u_int buffer[32] __attribute__((aligned(64)));

/* Alternates between the two IOP buffers unless the previous DMA is still in flight. */
static void _send_to_iop(int port, int slot)
{
	sceSifDmaData dma[16]; /* only the first descriptor is sent */
	struct pad_act *act;
	u_int addr;
	u_int id;

	act = PadInfo[port][slot].act;
	if (sceSifDmaStat(PadInfo[port][slot].dma_id) >= 0) {
		if (isWarning) {
			printf("libpad: sceSifSetDma faild\n");
		}
		return;
	}
	addr = (u_int)PadInfo[port][slot].iop_act;
	act->count++;
	addr += (act->count & 1) * sizeof(*act);
	SyncDCache(act, act + 1);
	dma[0].data = (u_int)act;
	dma[0].addr = addr;
	dma[0].size = sizeof(*act);
	dma[0].mode = 0;
	id = sceSifSetDma(dma, 1);
	if (id == 0 && isWarning) {
		printf("libpad: sceSifSetDma faild\n");
	}
	PadInfo[port][slot].dma_id = id;
}

/* PADMAN may not have registered both servers yet. */
#define PAD_BIND(index, server) \
    while (1) { \
        int delay; \
        sceSifBindRpc(&padsif[index], server, 0); \
        if (padsif[index].serve) { \
            break; \
        } \
        delay = PAD_BIND_DELAY; \
        while (delay--) \
            ; \
    }

int scePadInit(int mode)
{
	int ver;

	/* the frames must have the layout PADMAN writes */
	if (sizeof(tPadDma) != PAD_FRAME_SIZE) {
		if (isWarning) {
			printf("libpad: tPadDma Structure Invalid\n");
		}
		return 0;
	}
	isInit = 1;
	PAD_BIND(0, PAD_SERVER1);
	PAD_BIND(1, PAD_SERVER2);
	ver = scePadGetModVersion();
	if ((ver >> 8) != PAD_VERSION_MAJOR) {
		if (isWarning) {
			printf("libpad: Module version mismatch ");
			printf("[libpad.a = %d.%d, padman.irx = %d.%d]\n", PAD_VERSION_MAJOR, PAD_VERSION_MINOR,
			    ver >> 8, ver & 0xff);
		}
		return 0;
	}
	return scePadInit2(mode);
}

int scePadInit2(int mode)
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
	buffer[PAD_COMMAND] = PAD_RPC_INIT;
	buffer[PAD_EE_ADDR] = 0;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	return buffer[PAD_RESULT];
}

int scePadEnd(void)
{
	buffer[PAD_COMMAND] = PAD_RPC_END;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	if (buffer[PAD_RESULT] == 1) {
		isInit = 0;
	}
	return buffer[PAD_RESULT];
}

int scePadPortOpen(int port, int slot, u_long128 *addr)
{
	tPadDma *p;
	struct pad_act *act;
	int i;

	if ((u_int)addr & (PAD_AREA_ALIGN - 1)) {
		if (isWarning) {
			printf("libpad: buffer addr is not 64 byte align. %08x\n", addr);
		}
		return 0;
	}
	if (PadInfo[port][slot].open == 1) {
		if (isWarning) {
			printf("libpad: pad port is already open [%d][%d]\n", port, slot);
		}
		return 0;
	}
	p = (tPadDma *)addr;
	for (i = 0; i < 2; i++, p++) {
		p->frame = 0;
		p->state = scePadStateExecCmd;
		p->req_state = scePadReqStateBusy;
		p->data_ready = 0;
		memset(p->data, 0xff, sizeof(p->data));
		p->length = 0;
	}
	buffer[PAD_COMMAND] = PAD_RPC_OPEN;
	buffer[PAD_PORT] = port;
	buffer[PAD_SLOT] = slot;
	buffer[PAD_EE_ADDR] = (u_int)addr;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	act = dma_iop_data[port][slot];
	PadInfo[port][slot].open = 1; /* NOTE: bug: marked open even if PADMAN failed to open the slot */
	PadInfo[port][slot].data = (tPadDma *)addr;
	PadInfo[port][slot].iop_act = ((struct pad_act **)buffer)[PAD_OPEN_IOP_ACT];
	PadInfo[port][slot].act = act;
	act->count = 0;
	PadInfo[port][slot].dma_id = 0;
	return buffer[PAD_RESULT];
}

int scePadPortClose(int port, int slot)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	buffer[PAD_COMMAND] = PAD_RPC_CLOSE;
	buffer[PAD_PORT] = port;
	buffer[PAD_SLOT] = slot;
	buffer[PAD_CLOSE_WAIT] = 1;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	PadInfo[port][slot].open = 0; /* NOTE: bug: marked closed even if PADMAN refused the request */
	return buffer[PAD_RESULT];
}

/* Returns the more recent of the two frames for this slot. */
tPadDma *scePadGetDmaStr(int port, int slot)
{
	tPadDma *data = PadInfo[port][slot].data;
	int cur;

	SyncDCache(data, (u_char *)data + scePadDmaBufferMax * sizeof(u_long128));
	cur = data[0].frame < data[1].frame; /* NOTE: bug: picks the older frame when the sign bit first sets */
	return &data[cur];
}

int scePadGetFrameCount(int port, int slot)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	return scePadGetDmaStr(port, slot)->frame;
}

int scePadRead(int port, int slot, u_char *rdata)
{
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	memcpy(rdata, data->data, data->length);
	return data->length;
}

int scePadGetState(int port, int slot)
{
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return scePadStateClosed;
	}
	data = scePadGetDmaStr(port, slot);
	if (data->state == scePadStateStable) {
		if (data->req_state == scePadReqStateBusy) {
			return scePadStateExecCmd;
		}
	}
	return data->state;
}

static char *PadStateStr[] = {
	"DISCONNECT",
	"",
	"FINDCTP1",
	"",
	"",
	"EXECCMD",
	"STABLE",
	"ERROR",
};

static char *ReqStateStr[] = {
	"COMPLETE",
	"FAILED",
	"BUSY",
};

void scePadStateIntToStr(int state, char *str)
{
	if (state >= 0 && state <= scePadStateError) {
		strcpy(str, PadStateStr[state]);
	} else {
		strcpy(str, "");
	}
}

/* Marks the current frame locally until PADMAN supplies the next one. */
int scePadSetReqState(int port, int slot, int state)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	scePadGetDmaStr(port, slot)->req_state = state;
	return 1;
}

int scePadGetReqState(int port, int slot)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	return scePadGetDmaStr(port, slot)->req_state;
}

void scePadReqIntToStr(int state, char *str)
{
	if (state >= 0 && state < 4) {     /* NOTE: bug: ReqStateStr has 3 entries */
		strcpy(str, ReqStateStr[state]);
	} else {
		strcpy(str, "");
	}
}

/* Returns the number of actuators for actno -1. */
int scePadInfoAct(int port, int slot, int actno, int term)
{
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	if (data->ok != TASK_UPDATE_PAD) {
		return 0;
	}
	if (data->mode_config < MODE_CONFIG_READY) {
		return 0;
	}
	if (actno >= data->nr_acts) { /* NOTE: bug: indices below -1 read before act_data */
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

/* Returns the number of combinations for listno -1, or the size of one combination for offs -1. */
int scePadInfoComb(int port, int slot, int listno, int offs)
{
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	if (data->ok != TASK_UPDATE_PAD) {
		return 0;
	}
	if (data->mode_config < MODE_CONFIG_READY) {
		return 0;
	}
	if (listno == -1) {
		return data->nr_combs;
	}
	if (listno >= data->nr_combs) { /* NOTE: bug: indices below -1 read before comb_data */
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

/* Returns the number of modes for InfoModeIdTable with offs -1. */
int scePadInfoMode(int port, int slot, int term, int offs)
{
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	if (data->ok != TASK_UPDATE_PAD) {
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
		if (offs < data->nr_modes) { /* NOTE: bug: indices below -1 read before mode_table */
			return data->mode_table[offs];
		}
		return 0;
	}
	return 0;
}

int scePadSetMainMode(int port, int slot, int offs, int lock)
{
	buffer[PAD_COMMAND] = PAD_RPC_SET_MAIN_MODE;
	buffer[PAD_PORT] = port;
	buffer[PAD_SLOT] = slot;
	buffer[PAD_MODE_OFFS] = offs;
	buffer[PAD_MODE_LOCK] = lock;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	if (buffer[PAD_MODE_RESULT] == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	return buffer[PAD_MODE_RESULT];
}

/* Uses the frame and actuator buffers of an already open slot. */
int scePadSetActDirect(int port, int slot, const u_char *data)
{
	struct pad_act *act;
	u_char *p;
	int i;

	if (scePadGetDmaStr(port, slot)->ok != TASK_UPDATE_PAD) {
		return 0;
	}
	act = PadInfo[port][slot].act;
	p = act->data;
	for (i = 0; i < PAD_ACT_SIZE; i++) {
		p[i] = data[i];
	}
	act->size = PAD_ACT_SIZE;
	act->valid = 1;
	_send_to_iop(port, slot);
	return 1; /* NOTE: bug: returns success even if the transfer did not start */
}

int scePadSetActAlign(int port, int slot, const u_char *data)
{
	u_int *buf = buffer;
	u_char *p;
	int i;

	buf[PAD_COMMAND] = PAD_RPC_SET_ACT_ALIGN;
	buf[PAD_PORT] = port;
	buf[PAD_SLOT] = slot;
	p = (u_char *)&buf[PAD_ALIGN_DATA];
	for (i = 0; i < PAD_ACT_SIZE; i++) {
		p[i] = data[i];
	}
	if (PAD_CALL(buf) < 0) {
		return 0;
	}
	if (buf[PAD_ALIGN_RESULT] == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	return buf[PAD_ALIGN_RESULT];
}

int scePadGetButtonMask(int port, int slot)
{
	tPadDma *data;

	if (!PadInfo[port][slot].open) {
		return 0;
	}
	data = scePadGetDmaStr(port, slot);
	if (data->ok != TASK_UPDATE_PAD) {
		return 0;
	}
	if (data->mode_config < MODE_CONFIG_READY) {
		return 0;
	}
	if (data->model < PAD_BUTTON_MASK_MODEL) {
		return 0;
	}
	return (u_long)data->button_mask[0] + ((u_long)data->button_mask[1] << 8) + ((u_long)data->button_mask[2] << 16)
	    + ((u_long)data->button_mask[3] << 24);
}

int scePadSetButtonInfo(int port, int slot, int info)
{
	buffer[PAD_COMMAND] = PAD_RPC_SET_BUTTON_INFO;
	buffer[PAD_PORT] = port;
	buffer[PAD_SLOT] = slot;
	buffer[PAD_BUTTON_INFO] = info;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	if (buffer[PAD_BUTTON_RESULT] == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	return buffer[PAD_BUTTON_RESULT];
}

int scePadInfoPressMode(int port, int slot)
{
	if (!PadInfo[port][slot].open) { /* redundant as written */
		return 0;
	}
	return scePadGetButtonMask(port, slot) == PAD_BUTTON_MASK;
}

int scePadEnterPressMode(int port, int slot)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	return scePadSetButtonInfo(port, slot, PAD_PRESS_BUTTONS);
}

int scePadExitPressMode(int port, int slot)
{
	if (!PadInfo[port][slot].open) {
		return 0;
	}
	return scePadSetButtonInfo(port, slot, 0);
}

int scePadSetVrefParam(int port, int slot, const u_char *data)
{
	buffer[PAD_COMMAND] = PAD_RPC_SET_VREF_PARAM;
	buffer[PAD_PORT] = port;
	buffer[PAD_SLOT] = slot;
	memcpy(&buffer[PAD_VREF_DATA], data, PAD_PRESS_COUNT);
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	if (buffer[PAD_VREF_RESULT] == 1) {
		scePadSetReqState(port, slot, scePadReqStateBusy);
	}
	return buffer[PAD_VREF_RESULT];
}

int scePadGetPortMax(void)
{
	buffer[PAD_COMMAND] = PAD_RPC_GET_PORT_MAX;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	return buffer[PAD_RESULT];
}

int scePadGetSlotMax(int port)
{
	buffer[PAD_COMMAND] = PAD_RPC_GET_SLOT_MAX;
	buffer[PAD_PORT] = port;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	return buffer[PAD_RESULT];
}

int scePadGetModVersion(void)
{
	buffer[PAD_COMMAND] = PAD_RPC_GET_MOD_VERSION;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	return buffer[PAD_RESULT];
}

/* Changes warnings on the IOP only. */
int scePadSetWarningLevel(int level)
{
	buffer[PAD_COMMAND] = PAD_RPC_SET_WARNING_LEVEL;
	buffer[PAD_WARNING_LEVEL] = level;
	if (PAD_CALL(buffer) < 0) {
		return 0;
	}
	return buffer[PAD_WARNING_RESULT];
}
