/*
 * SBIOS calls 208 to 212. RMMAN polls receivers on the controller ports
 * and sends a frame to each open slot by DMA.
 */

#include "remocon.h"

#define RM_SERVER       0x80000c00

enum {
	RM_RPC_END = 1,
	RM_RPC_INIT = 3,
	RM_RPC_CLOSE = 4,
	RM_RPC_OPEN = 5,
};

/* The kernel receives only the leading fields of the 128-byte DMA record. */
typedef struct {
	u_char data[RM_DATA_SIZE];
	int frame;
	int unused_24;              /* unused, but part of the layout */
	int connected;
	int state;
	u_char req_state;           /* initialized here, left unset by the IOP */
} tRmDma;

#define RM_MAX_PORT  2
#define RM_MAX_SLOT  4

struct rm_packet {
	int command;
	int port;
	int slot;
	int result;
	union {
		void *addr;
		int close_arg;              /* ignored by RMMAN */
	} u;
	int stat;
	u_char unused_18[104];      /* unused, but part of the layout */
};

struct rm_slot {
	int open;
	tRmDma *data;               /* the two records */
	int stat;                   /* unused, but part of the layout */
	int unused_0c;              /* unused, but part of the layout */
	int unused_10[4];           /* unused, but part of the layout */
	int unused_20[12];          /* unused, but part of the layout */
};

static int isInit = 0;          /* unused, but part of the layout */
static struct rm_packet buffer __attribute__((aligned(EE_CACHE_LINE)));
static struct rm_slot RmInfo[RM_MAX_PORT][RM_MAX_SLOT];
static u_char rmbuf[RM_MAX_PORT][RM_MAX_SLOT][2 * RM_DMA_RECORD] __attribute__((aligned(EE_CACHE_LINE)));
static sceSifClientData rmsif;

static void _rmbind_end(void *p);
static void _rminit_end(void *p);
static void _rmend_end(void *p);
static void _rmportopen_end(void *p);
static void _rmportclose_end(void *p);

int sbcall_remoconinit(struct sbr_common_arg *arg)
{
	isInit = 1;
	memset(&rmsif, 0, sizeof(rmsif));
	return sceSifBindRpc(&rmsif, RM_SERVER, SIF_RPCM_NOWAIT, _rmbind_end, arg);
}

static void _rmbind_end(void *p)
{
	struct sbr_common_arg *arg = p;

	if (!rmsif.serve) {
		SBR_RESULT(arg, 0);
		return;
	}
	buffer.command = RM_RPC_INIT;
	if (RM_CALL(&rmsif, &buffer, _rminit_end, arg) < 0) {
		isInit = 0;
		SBR_RESULT(arg, 0);
	}
}

static void _rminit_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, buffer.result);
}

int sbcall_remoconend(struct sbr_common_arg *arg)
{
	buffer.command = RM_RPC_END;
	return RM_CALL(&rmsif, &buffer, _rmend_end, arg);
}

static void _rmend_end(void *p)
{
	struct sbr_common_arg *arg = p;

	if (buffer.result) {
		isInit = 0;
	}
	SBR_RESULT(arg, buffer.result);
}

int sbcall_remoconportopen(struct sbr_common_arg *arg)
{
	struct sbr_remocon_portopen_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	void *addr = rmbuf[port][slot];
	tRmDma *data;
	int i;

	if (RmInfo[port][slot].open == 1) {
		SBR_RESULT(arg, 1);
		return 0;
	}
	if ((u_int)addr & (EE_CACHE_LINE - 1)) {  /* redundant as written */
		SBR_RESULT(arg, 0);
		return 0;
	}
	data = (tRmDma *)addr;
	for (i = 0; i < 2; data++, i++) {  /* NOTE: bug: misses the second record at byte 128 */
		data->frame = 0;
		data->state = RM_STATE_EXECCMD;
		data->req_state = RM_RSTATE_BUSY;
		memset(data->data, 0xff, sizeof(data->data));
		data->connected = 0;
	}
	buffer.command = RM_RPC_OPEN;
	buffer.port = port;
	buffer.slot = slot;
	buffer.u.addr = addr;
	return RM_CALL(&rmsif, &buffer, _rmportopen_end, arg);
}

static void _rmportopen_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_remocon_portopen_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	struct rm_packet *pkt = &buffer;
	int ofs = slot * sizeof(struct rm_slot) + port * sizeof(RmInfo[0]);
	struct rm_slot *rm = (struct rm_slot *)((u_char *)RmInfo + ofs);
	int *q = (int *)((u_char *)RmInfo[0][0].unused_10 + ofs);

	rm->open = 1;
	rm->data = (tRmDma *)rmbuf[port][slot];
	rm->stat = pkt->stat;
	q[0] = 0;
	q[1] = 0;
	q[2] = 0;
	q[3] = 0;
	SBR_RESULT(arg, pkt->result);
}

int sbcall_remoconportclose(struct sbr_common_arg *arg)
{
	struct sbr_remocon_portopen_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;

	buffer.command = RM_RPC_CLOSE;
	buffer.port = port;
	buffer.slot = slot;
	buffer.u.close_arg = 1;
	return RM_CALL(&rmsif, &buffer, _rmportclose_end, arg);
}

static void _rmportclose_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_remocon_portopen_arg *a = arg->arg;
	int port = a->port;
	int slot = a->slot;
	struct rm_packet *pkt = &buffer;

	if (pkt->result == 1) {
		RmInfo[port][slot].open = 0;
	}
	SBR_RESULT(arg, pkt->result);
}

/* Returns the more recent of the two DMA records. */
static tRmDma *rmGetDmaStr(int port, int slot)
{
	tRmDma *data[2];

	data[0] = RmInfo[port][slot].data;
	data[1] = (tRmDma *)((u_char *)data[0] + RM_DMA_RECORD);
	sceSifWriteBackDCache(data, 2 * RM_DMA_RECORD);  /* NOTE: bug: the pointers, not the records */
	return data[data[0]->frame < data[1]->frame];
}

int sbcall_remoconread(struct sb_remocon_read_arg *arg)
{
	int port = arg->port;
	int slot = arg->slot;
	int len;
	tRmDma *data;

	if (!RmInfo[port][slot].open) {
		return -1;
	}
	len = sizeof(tRmDma);
	if (arg->len < len) {
		len = arg->len;
	}
	data = rmGetDmaStr(port, slot);
	memcpy(arg->buf, data, len);
	return len;
}
