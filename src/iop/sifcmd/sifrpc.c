/*
 * SIF RPC, the IOP's end of the remote procedure calls (clients and servers)
 * carried by the SIF commands. A client waiting for an answer sleeps on its own
 * bit of an event flag.
 */

#include <kernel.h>
#include <sif.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include "sifcmdpriv.h"

#define RPC_PACKET_SIZE     64
#define RPC_PACKET_COUNT    32

#define PACKET_F_ALLOC      0x02
#define PACKET_F_TEMP       0x04    /* use the request index in the reply pool */
#define PACKET_INDEX_SHIFT  16      /* the slot of the packet, in rec_id */

/* call.rmode selects how the server completes the request */
#define RPC_REPLY_DMA       0
#define RPC_REPLY_CMD       1

#define SIF_SREG_RPCINIT    0       /* set once the IOP's end of the RPC is up */

struct rpc_data {
	int pid;                    /* request id counter */
	u_char *pkt_table;          /* requests to the EE */
	int pkt_table_len;
	int unused1;                /* unused, but part of the layout */
	int unused2;                /* unused, but part of the layout */
	u_char *rdata_table;        /* replies to the EE */
	int rdata_table_len;
	u_char *client_table;
	int client_table_len;
	int rdata_table_idx;
	sceSifQueueData *active_queue;
	int evfid;                  /* the event flag the clients wait on */
	u_int evf_bits;             /* its bits in use */
};

static int _sceSifInitCheck = 0;
static u_char _packet_buffer[RPC_PACKET_COUNT * RPC_PACKET_SIZE];
static u_char _free_buffer[RPC_PACKET_COUNT * RPC_PACKET_SIZE];
static u_char _free_buffer2[RPC_PACKET_COUNT * RPC_PACKET_SIZE];
static struct rpc_data sif_rpc_data;

static void _request_end(void *packet, void *data);
static void _request_rdata(void *packet, void *data);
static void _request_bind(void *packet, void *data);
static void _request_call(void *packet, void *data);

void sceSifInitRpc(u_int mode)
{
	struct EventFlagParam efp;
	sceSifCmdSRData *sr;
	int oldstat;

	sceSifInitCmd();
	CpuSuspendIntr(&oldstat);
	if (_sceSifInitCheck) {
		CpuResumeIntr(oldstat);
	} else {
		_sceSifInitCheck = 1;
		sif_rpc_data.pkt_table = _packet_buffer;
		sif_rpc_data.pkt_table_len = RPC_PACKET_COUNT;
		sif_rpc_data.unused1 = 0;
		sif_rpc_data.unused2 = 0;
		sif_rpc_data.rdata_table = _free_buffer;
		sif_rpc_data.rdata_table_len = RPC_PACKET_COUNT;
		sif_rpc_data.client_table = _free_buffer2;
		sif_rpc_data.client_table_len = RPC_PACKET_COUNT;
		sif_rpc_data.rdata_table_idx = 0;
		sif_rpc_data.pid = 1;
		sceSifAddCmdHandler(SIF_CMDC_RPC_END, _request_end, &sif_rpc_data);
		sceSifAddCmdHandler(SIF_CMDC_RPC_BIND, _request_bind, &sif_rpc_data);
		sceSifAddCmdHandler(SIF_CMDC_RPC_CALL, _request_call, &sif_rpc_data);
		sceSifAddCmdHandler(SIF_CMDC_RPC_RDATA, _request_rdata, &sif_rpc_data);
		efp.attr = EA_MULTI;
		efp.initPattern = 0;
		sif_rpc_data.evfid = CreateEventFlag(&efp); /* NOTE: bug: efp.option is uninitialized */
		sif_rpc_data.evf_bits = 0;
		CpuResumeIntr(oldstat);

		/* tell the EE through its soft register */
		sr = (sceSifCmdSRData *)_packet_buffer;
		sr->rno = SIF_SREG_RPCINIT;
		sr->value = 1;
		sceSifSendCmd(SIF_CMDC_SET_SREG, sr, sizeof(*sr), NULL, NULL, 0);
	}
	WaitEventFlag(GetSystemStatusFlag(), STATUS_RPC_INIT, WEF_AND, NULL);
}

/* Takes a free bit of the event flag; -1 if there is none. */
static int _sceRpcGetEvfBit(struct rpc_data *rd)
{
	int oldstat;
	int i;

	CpuSuspendIntr(&oldstat);
	for (i = 0; i < (int)sizeof(rd->evf_bits) * 8; i++) {
		if (!(rd->evf_bits & (1U << i))) {
			rd->evf_bits |= 1U << i;
			CpuResumeIntr(oldstat);
			return i;
		}
	}
	CpuResumeIntr(oldstat);
	return -1;
}

static void _sceRpcFreeEvfBit(struct rpc_data *rd, int bit)
{
	int oldstat;

	CpuSuspendIntr(&oldstat);
	rd->evf_bits &= ~(1U << bit);
	CpuResumeIntr(oldstat);
}

#define WAIT_FOR_REPLY(client) \
    { \
        WaitEventFlag(sif_rpc_data.evfid, 1U << (client)->rpcd.tid, WEF_AND, NULL); \
        ClearEventFlag(sif_rpc_data.evfid, ~(1U << (client)->rpcd.tid)); \
        _sceRpcFreeEvfBit(&sif_rpc_data, (client)->rpcd.tid); \
    }

/* Takes a free request packet. */
static sceSifRpcPkt *_sceRpcGetPacket(struct rpc_data *rd)
{
	sceSifRpcPkt *pkt;
	int oldstat;
	int pid;
	int i;

	CpuSuspendIntr(&oldstat);
	pkt = (sceSifRpcPkt *)rd->pkt_table;
	for (i = 0; i < rd->pkt_table_len; i++, pkt = (sceSifRpcPkt *)((u_char *)pkt + RPC_PACKET_SIZE)) {
		if (!(pkt->rec_id & PACKET_F_ALLOC)) {
			pkt->rec_id = (i << PACKET_INDEX_SHIFT) | PACKET_F_TEMP | PACKET_F_ALLOC;
			if (++rd->pid == 1) {
				pid = 1;
				rd->pid++;
			} else {
				pid = rd->pid;
			}
			pkt->rpc_id = pid;
			pkt->pkt_addr = pkt;
			CpuResumeIntr(oldstat);
			return pkt;
		}
	}
	CpuResumeIntr(oldstat);
	return NULL;
}

static void _sceRpcFreePacket(sceSifRpcPkt *pkt)
{
	pkt->rpc_id = 0;
	pkt->rec_id &= ~PACKET_F_ALLOC;
}

/* Next reply packet, in turn. */
static void *_sceRpcGetFPacket(struct rpc_data *rd)
{
	u_char *p;

	rd->rdata_table_idx %= rd->rdata_table_len;
	p = rd->rdata_table + rd->rdata_table_idx * RPC_PACKET_SIZE;
	rd->rdata_table_idx++;
	return p;
}

static void *_sceRpcGetFPacket2(struct rpc_data *rd, int rid)
{
	if (rid < 0 || rid >= rd->client_table_len) {
		return _sceRpcGetFPacket(rd);
	}
	return rd->client_table + rid * RPC_PACKET_SIZE;
}

/* The EE has answered a bind, a call or a data request. */
static void _request_end(void *packet, void *data)
{
	struct rpc_data *rd = data;
	sceSifRpcPkt *pkt = packet;
	sceSifClientData *client;
	sceSifClientData *cd;

	switch (pkt->u.rend.cid) {
	case SIF_CMDC_RPC_CALL:
		cd = pkt->client;
		if (cd->func) {
			cd->func(cd->para);
		}
		break;
	case SIF_CMDC_RPC_BIND:
		cd = pkt->client;
		cd->serve = pkt->u.rend.server;
		cd->buff = pkt->u.rend.buff;
		cd->cbuff = pkt->u.rend.cbuff;
		break;
	case SIF_CMDC_RPC_RDATA:
		break;
	}
	client = pkt->client;
	if (client->rpcd.tid >= 0) {
		iSetEventFlag(rd->evfid, 1U << client->rpcd.tid);
	}
	_sceRpcFreePacket(client->rpcd.paddr);
	client->rpcd.paddr = NULL;
}

/* The EE asks for data of the IOP. */
static void _request_rdata(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifRpcPkt *rpkt;

	rpkt = _sceRpcGetFPacket(data);
	rpkt->pkt_addr = pkt->pkt_addr;
	rpkt->client = pkt->client;
	rpkt->u.rend.cid = SIF_CMDC_RPC_RDATA;
	isceSifSendCmd(SIF_CMDC_RPC_END, rpkt, RPC_PACKET_SIZE, pkt->u.rdata.src, pkt->u.rdata.dest,
	    pkt->u.rdata.size); /* NOTE: bug: a full DMA queue loses the reply */
}

int sceSifGetOtherData(sceSifReceiveData *rd, void *src, void *dest, int size, u_int mode)
{
	sceSifRpcPkt *pkt;

	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	rd->rpcd.paddr = pkt;
	rd->rpcd.pid = pkt->rpc_id;
	pkt->pkt_addr = pkt; /* redundant as written */
	pkt->client = (sceSifClientData *)rd;
	pkt->u.rdata.src = src;
	pkt->u.rdata.dest = dest;
	pkt->u.rdata.size = size;

	if (!(mode & SIF_RPCM_NOWAIT)) {
		rd->rpcd.tid = _sceRpcGetEvfBit(&sif_rpc_data);
		if (rd->rpcd.tid < 0) {
			_sceRpcFreePacket(pkt);
			return -SIF_RPCE_EVF;
		}
		if (!sceSifSendCmd(SIF_CMDC_RPC_RDATA, pkt, RPC_PACKET_SIZE, NULL, NULL, 0)) {
			_sceRpcFreePacket(pkt);
			_sceRpcFreeEvfBit(&sif_rpc_data, rd->rpcd.tid);
			return -SIF_RPCE_SENDP;
		}
		WAIT_FOR_REPLY(rd);
	} else {
		rd->rpcd.tid = -1;
		if (!sceSifSendCmd(SIF_CMDC_RPC_RDATA, pkt, RPC_PACKET_SIZE, NULL, NULL, 0)) {
			_sceRpcFreePacket(pkt);
			return -SIF_RPCE_SENDP;
		}
	}
	return 0;
}

/* The server registered for a command. */
static sceSifServeData *_search_svdata(u_int command, struct rpc_data *rd)
{
	sceSifQueueData *qd;
	sceSifServeData *sd;

	for (qd = rd->active_queue; qd; qd = qd->next) {
		for (sd = qd->link; sd; sd = sd->link) {
			if (sd->command == command) {
				return sd;
			}
		}
	}
	return NULL;
}

/* The EE binds to a server of the IOP. */
static void _request_bind(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifRpcPkt *rend;
	sceSifServeData *sd;

	rend = _sceRpcGetFPacket(data);
	rend->pkt_addr = pkt->pkt_addr;
	rend->client = pkt->client;
	rend->u.rend.cid = SIF_CMDC_RPC_BIND;
	sd = _search_svdata(pkt->u.bind.sid, data);
	if (!sd) {
		rend->u.rend.server = NULL;
		rend->u.rend.buff = NULL;
		rend->u.rend.cbuff = NULL;
	} else {
		rend->u.rend.server = sd;
		rend->u.rend.buff = sd->buff;
		rend->u.rend.cbuff = sd->cbuff;
	}
	isceSifSendCmd(SIF_CMDC_RPC_END, rend, RPC_PACKET_SIZE, NULL, NULL,
	    0); /* NOTE: bug: a full DMA queue loses the reply */
}

int sceSifBindRpc(sceSifClientData *bd, u_int request, u_int mode)
{
	sceSifRpcPkt *pkt;

	bd->command = 0;
	bd->serve = NULL;
	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	bd->rpcd.paddr = pkt;
	bd->rpcd.pid = pkt->rpc_id;
	pkt->pkt_addr = pkt; /* redundant as written */
	pkt->client = bd;
	pkt->u.bind.sid = request;

	if (!(mode & SIF_RPCM_NOWAIT)) {
		bd->rpcd.tid = _sceRpcGetEvfBit(&sif_rpc_data);
		if (bd->rpcd.tid < 0) {
			_sceRpcFreePacket(pkt);
			return -SIF_RPCE_EVF;
		}
		if (!sceSifSendCmd(SIF_CMDC_RPC_BIND, pkt, RPC_PACKET_SIZE, NULL, NULL, 0)) {
			_sceRpcFreePacket(pkt);
			_sceRpcFreeEvfBit(&sif_rpc_data, bd->rpcd.tid);
			return -SIF_RPCE_SENDP;
		}
		WAIT_FOR_REPLY(bd);
	} else {
		bd->rpcd.tid = -1;
		if (!sceSifSendCmd(SIF_CMDC_RPC_BIND, pkt, RPC_PACKET_SIZE, NULL, NULL, 0)) {
			_sceRpcFreePacket(pkt);
			return -SIF_RPCE_SENDP;
		}
	}
	return 0;
}

/* The EE calls a server of the IOP: queues the request for its thread. */
static void _request_call(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifServeData *sd = pkt->u.call.server;
	sceSifQueueData *qd = sd->base;

	if (qd->start == NULL) {
		qd->start = sd;
		qd->end = sd;
	} else {
		qd->end->next = sd;
		qd->end = sd;
	}
	sd->paddr = pkt->pkt_addr;
	sd->client = pkt->client;
	sd->fno = pkt->u.call.fno;
	sd->size = pkt->u.call.ssize;
	sd->receive = pkt->u.call.receive;
	sd->rsize = pkt->u.call.rsize;
	sd->rmode = pkt->u.call.rmode;
	sd->rid = pkt->rec_id;
	if (qd->key >= 0 && qd->active == 0) {
		iWakeupThread(qd->key);
	}
}

int sceSifCallRpc(sceSifClientData *bd, u_int fno, u_int mode, void *send, int ssize, void *receive, int rsize,
    sceSifEndFunc end_function, void *end_param)
{
	sceSifRpcPkt *pkt;

	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	bd->rpcd.paddr = pkt;
	bd->rpcd.pid = pkt->rpc_id;
	bd->func = end_function;
	bd->para = end_param;
	pkt->pkt_addr = pkt; /* redundant as written */
	pkt->client = bd;
	pkt->u.call.fno = fno;
	pkt->u.call.ssize = ssize;
	pkt->u.call.receive = receive;
	pkt->u.call.rsize = rsize;
	pkt->u.call.server = bd->serve;

	if (mode & SIF_RPCM_NOWAIT) {
		if (!end_function) {
			pkt->u.call.rmode = RPC_REPLY_DMA;
		} else {
			pkt->u.call.rmode = RPC_REPLY_CMD;
		}
		bd->rpcd.tid = -1;
		if (!sceSifSendCmd(SIF_CMDC_RPC_CALL, pkt, RPC_PACKET_SIZE, send, bd->buff, ssize)) {
			_sceRpcFreePacket(pkt);
			return -SIF_RPCE_SENDP;
		}
	} else {
		pkt->u.call.rmode = RPC_REPLY_CMD;
		bd->rpcd.tid = _sceRpcGetEvfBit(&sif_rpc_data);
		if (bd->rpcd.tid < 0) {
			_sceRpcFreePacket(pkt);
			return -SIF_RPCE_EVF;
		}
		if (!sceSifSendCmd(SIF_CMDC_RPC_CALL, pkt, RPC_PACKET_SIZE, send, bd->buff, ssize)) {
			_sceRpcFreePacket(pkt);
			_sceRpcFreeEvfBit(&sif_rpc_data, bd->rpcd.tid);
			return -SIF_RPCE_SENDP;
		}
		WAIT_FOR_REPLY(bd);
	}
	return 0;
}

/* Nonzero while the request of cd is still being processed. */
int sceSifCheckStatRpc(sceSifRpcData *cd)
{
	sceSifRpcPkt *pkt = cd->paddr;

	if (pkt == NULL || cd->pid != pkt->rpc_id || !(pkt->rec_id & PACKET_F_ALLOC)) {
		return 0;
	}
	return 1;
}

void sceSifSetRpcQueue(sceSifQueueData *qd, int key)
{
	sceSifQueueData *q;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	qd->key = key;
	qd->active = 0;
	qd->link = NULL;
	qd->start = NULL;
	qd->end = NULL;
	qd->next = NULL;
	if (!sif_rpc_data.active_queue) {
		sif_rpc_data.active_queue = qd;
	} else {
		for (q = sif_rpc_data.active_queue; q->next; q = q->next)
			;
		q->next = qd;
	}
	CpuResumeIntr(oldstat);
}

void sceSifRegisterRpc(sceSifServeData *sd, u_int command, sceSifRpcFunc func, void *buff, sceSifRpcFunc cfunc,
    void *cbuff, sceSifQueueData *qd)
{
	sceSifServeData *s;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	sd->command = command;
	sd->func = func;
	sd->buff = buff;
	sd->next = NULL;
	sd->link = NULL;
	sd->cfunc = cfunc;
	sd->cbuff = cbuff;
	sd->base = qd;
	if (!qd->link) {
		qd->link = sd;
	} else {
		for (s = qd->link; s->link; s = s->link)
			;
		s->link = sd;
	}
	CpuResumeIntr(oldstat);
}

/* Returns the previous server, the removed head itself, or NULL if absent. */
sceSifServeData *sceSifRemoveRpc(sceSifServeData *sd, sceSifQueueData *qd)
{
	sceSifServeData *s;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	if ((s = qd->link) == sd) {
		qd->link = s->link;
	} else {
		while (s) {
			if (s->link == sd) {
				s->link = sd->link;
				break;
			}
			s = s->link;
		}
	}
	CpuResumeIntr(oldstat);
	return s;
}

/* Returns the previous queue, the removed head itself, or NULL if absent. */
sceSifQueueData *sceSifRemoveRpcQueue(sceSifQueueData *qd)
{
	sceSifQueueData *q;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	if ((q = sif_rpc_data.active_queue) == qd) {
		sif_rpc_data.active_queue = q->next;
	} else {
		while (q) {
			if (q->next == qd) {
				q->next = qd->next;
				break;
			}
			q = q->next;
		}
	}
	CpuResumeIntr(oldstat);
	return q;
}

sceSifServeData *sceSifGetNextRequest(sceSifQueueData *qd)
{
	sceSifServeData *sd;
	int oldstat;

	CpuSuspendIntr(&oldstat);
	sd = qd->start;
	if (!sd) {
		qd->active = 0;
	} else {
		qd->active = 1;
		qd->start = sd->next; /* NOTE: bug: requeuing sd can bring its old successor back */
	}
	CpuResumeIntr(oldstat);
	return sd;
}

/* Runs the server function of a request and sends the result back. */
void sceSifExecRequest(sceSifServeData *sd)
{
	sceSifDmaData dmat[2];
	sceSifRpcPkt *pkt;
	void *rec;
	int size;
	u_int dma_id;
	int count;
	int delay;
	int oldstat;

	size = 0;
	rec = sd->func(sd->fno, sd->buff, sd->size);
	if (rec) {
		size = sd->rsize;
	}

	CpuSuspendIntr(&oldstat);
	if (sd->rid & PACKET_F_TEMP) {
		pkt = _sceRpcGetFPacket2(&sif_rpc_data, sd->rid >> PACKET_INDEX_SHIFT);
	} else {
		pkt = _sceRpcGetFPacket(&sif_rpc_data);
	}
	CpuResumeIntr(oldstat);

	pkt->client = sd->client;
	pkt->u.rend.cid = SIF_CMDC_RPC_CALL;

	if (sd->rmode != RPC_REPLY_DMA) {
		/* the client waits or has an end function: answer with a command */
		while (!sceSifSendCmd(SIF_CMDC_RPC_END, pkt, RPC_PACKET_SIZE, rec, sd->receive, size))
			;
		return;
	}

	/* otherwise the reply packet just goes over the request */
	pkt->rpc_id = 0;
	pkt->rec_id = 0;
	count = 0;
	if (size > 0) {
		dmat[count].data = (u_int)rec;
		dmat[count].addr = (u_int)sd->receive;
		dmat[count].size = size;
		dmat[count].mode = 0;
		count++;
	}
	dmat[count].data = (u_int)pkt;
	dmat[count].addr = (u_int)sd->paddr;
	dmat[count].size = RPC_PACKET_SIZE;
	dmat[count].mode = 0;
	count++;
	do {
		CpuSuspendIntr(&oldstat);
		dma_id = sceSifSetDma(dmat, count);
		CpuResumeIntr(oldstat);
		if (!dma_id) {
			delay = 0x10000;
			while (delay--)
				;
		}
	} while (!dma_id);
}

void sceSifRpcLoop(sceSifQueueData *qd)
{
	sceSifServeData *sd;

	while (1) {
		while ((sd = sceSifGetNextRequest(qd))) {
			sceSifExecRequest(sd);
		}
		SleepThread();
	}
}
