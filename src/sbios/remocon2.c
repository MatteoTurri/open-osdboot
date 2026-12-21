/*
 * SBIOS calls 213 to 218. RMMAN2 sends frames from the console's built-in
 * receiver by DMA.
 */

#include "remocon.h"

#define RM2_SERVER      0x80000c01

enum {
	RM2_RPC_END = 1,
	RM2_RPC_INIT = 2,
	RM2_RPC_CLOSE = 3,
	RM2_RPC_OPEN = 4,
	RM2_RPC_IRFEATURE = 6,
};

/* The kernel receives only the leading fields of the 128-byte DMA record. */
typedef struct {
	u_char data[RM_DATA_SIZE];
	int connected;
	int state;
	int req_state;              /* initialized here, left unset by the IOP */
	int frame;
} tRm2Dma;

/* a request to RMMAN2, which also carries the reply */
struct rm2_packet {
	int command;
	int result;
	union {
		void *addr;
		u_char feature;
	} u;
	int stat;
	u_char unused_10[112];      /* unused, but part of the layout */
};

struct rm2_port {
	int open;
	tRm2Dma *data;              /* the two records */
	int stat;                   /* unused, but part of the layout */
	int unused_0c[4];           /* unused, but part of the layout */
	int unused_1c[12];          /* unused, but part of the layout */
};

struct rm2_info {
	int init;                   /* unused, but part of the layout */
	struct rm2_port port;
};

static struct rm2_packet buffer __attribute__((aligned(EE_CACHE_LINE)));
static struct rm2_info Rm2Info;
static u_char rmbuf[2 * RM_DMA_RECORD] __attribute__((aligned(EE_CACHE_LINE)));
static sceSifClientData rmsif;

static void _rm2bind_end(void *p);
static void _rm2init_end(void *p);
static void _rm2end_end(void *p);
static void _rm2portopen_end(void *p);
static void _rm2portclose_end(void *p);
static void _rm2irfeature_end(void *p);

int sbcall_remocon2init(struct sbr_common_arg *arg)
{
	memset(&rmsif, 0, sizeof(rmsif));
	return sceSifBindRpc(&rmsif, RM2_SERVER, SIF_RPCM_NOWAIT, _rm2bind_end, arg);
}

static void _rm2bind_end(void *p)
{
	struct sbr_common_arg *arg = p;

	if (!rmsif.serve) {
		SBR_RESULT(arg, 0);
		return;
	}
	buffer.command = RM2_RPC_INIT;
	if (RM_CALL(&rmsif, &buffer, _rm2init_end, arg) < 0) {
		Rm2Info.init = 0;
		SBR_RESULT(arg, 0);
		return;
	}
	Rm2Info.init = 1;
}

static void _rm2init_end(void *p)
{
	struct sbr_common_arg *arg = p;

	SBR_RESULT(arg, buffer.result);
}

int sbcall_remocon2end(struct sbr_common_arg *arg)
{
	buffer.command = RM2_RPC_END;
	return RM_CALL(&rmsif, &buffer, _rm2end_end, arg);
}

static void _rm2end_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct rm2_packet *pkt = &buffer;

	if (pkt->result) {
		Rm2Info.init = 0;
	}
	SBR_RESULT(arg, pkt->result);
}

int sbcall_remocon2portopen(struct sbr_common_arg *arg)
{
	void *addr = rmbuf;
	tRm2Dma *data;
	int i;

	if (Rm2Info.port.open == 1) {
		SBR_RESULT(arg, 1);
		return 0;
	}
	if ((u_int)addr & (EE_CACHE_LINE - 1)) {  /* redundant as written */
		SBR_RESULT(arg, 0);
		return 0;
	}
	data = (tRm2Dma *)addr;
	for (i = 0; i < 2; data++, i++) {  /* NOTE: bug: misses the second record at byte 128 */
		data->frame = 0;
		data->state = RM_STATE_EXECCMD;
		data->req_state = RM_RSTATE_BUSY;
		memset(data->data, 0xff, sizeof(data->data));
		data->connected = 0;
	}
	buffer.command = RM2_RPC_OPEN;
	buffer.u.addr = addr;
	return RM_CALL(&rmsif, &buffer, _rm2portopen_end, arg);
}

static void _rm2portopen_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct rm2_packet *pkt = &buffer;
	struct rm2_port *rm = &Rm2Info.port;
	int *q = rm->unused_0c;
	int stat, result;

	rm->open = 1;
	rm->data = (tRm2Dma *)rmbuf;
	q[0] = 0;
	q[1] = 0;
	q[2] = 0;
	stat = pkt->stat;
	q[3] = 0;
	rm->stat = stat;
	result = pkt->result;
	if ((q = pkt->u.addr) != (int *)rm->data) {  /* redundant as written */
		stat = 0;
		q = 0;
	}
	SBR_RESULT(arg, result);
}

int sbcall_remocon2portclose(struct sbr_common_arg *arg)
{
	buffer.command = RM2_RPC_CLOSE;
	return RM_CALL(&rmsif, &buffer, _rm2portclose_end, arg);
}

static void _rm2portclose_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct rm2_packet *pkt = &buffer;

	if (pkt->result == 1) {
		Rm2Info.port.open = 0;
	}
	SBR_RESULT(arg, pkt->result);
}

/* Returns the more recent of the two DMA records. */
static tRm2Dma *rm2GetDmaStr(void)
{
	tRm2Dma *data[2];

	data[0] = Rm2Info.port.data;
	data[1] = (tRm2Dma *)((u_char *)data[0] + RM_DMA_RECORD);
	sceSifWriteBackDCache(data[0], 2 * RM_DMA_RECORD);
	return data[data[0]->frame < data[1]->frame];
}

int sbcall_remocon2read(struct sb_remocon_read_arg *arg)
{
	int len;
	tRm2Dma *data;

	if (!Rm2Info.port.open) {
		return -1;
	}
	len = sizeof(tRm2Dma);
	if (arg->len < len) {
		len = arg->len;
	}
	data = rm2GetDmaStr();
	memcpy(arg->buf, data, len);
	return len;
}

int sbcall_remocon2irfeature(struct sbr_common_arg *arg)
{
	buffer.command = RM2_RPC_IRFEATURE;
	return RM_CALL(&rmsif, &buffer, _rm2irfeature_end, arg);
}

static void _rm2irfeature_end(void *p)
{
	struct sbr_common_arg *arg = p;
	struct sbr_remocon2_feature_arg *a = arg->arg;
	struct rm2_packet *pkt = &buffer;

	a->feature = pkt->u.feature;
	SBR_RESULT(arg, pkt->result);
}
