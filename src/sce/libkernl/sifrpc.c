/* libkernl 2340: SIF RPC, the EE end of the remote procedure calls (clients and
 * servers) carried by the SIF commands. */

#include <eekernel.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include "libkernl_internal.h"

#define RPC_PACKET_SIZE     64
#define RPC_PACKET_COUNT    32

#define PACKET_F_ALLOC      0x01
#define PACKET_F_TEMP       0x04    /* use the request index in the reply pool */
#define PACKET_INDEX_SHIFT  16      /* the slot of the packet, in rec_id */

#define SIF_SREG_RPCINIT    0       /* set by the IOP once its end of the RPC is up */

enum {
	RPC_REPLY_DMA,
	RPC_REPLY_CMD
};

struct rpc_data {
	int pid;                    /* request id counter */
	u_char *pkt_table;          /* requests to the IOP */
	int pkt_table_len;
	int unused1;                /* unused, but part of the layout */
	int unused2;                /* unused, but part of the layout */
	u_char *rdata_table;        /* replies to the IOP */
	int rdata_table_len;
	u_char *client_table;       /* replies indexed by the client packet slot */
	int client_table_len;
	int rdata_table_idx;
	sceSifQueueData *active_queue;
};

static int _sceSifInitCheck = 0;
static u_char _packet_buffer[RPC_PACKET_COUNT * RPC_PACKET_SIZE] __attribute__((aligned(64)));
static u_char _free_buffer[RPC_PACKET_COUNT * RPC_PACKET_SIZE] __attribute__((aligned(64)));
static u_char _free_buffer2[RPC_PACKET_COUNT * RPC_PACKET_SIZE] __attribute__((aligned(64)));
static struct rpc_data sif_rpc_data __attribute__((aligned(64)));

void _request_end(void *packet, void *data);
void _request_rdata(void *packet, void *data);
void _request_bind(void *packet, void *data);
void _request_call(void *packet, void *data);

void sceSifInitRpc(u_int mode)
{
	sceSifCmdHdr *init_pkt;

	DI();
	if (_sceSifInitCheck) {
		EI();
		return;
	}
	_sceSifInitCheck = 1;
	EI();

	sceSifInitCmd();

	DI();
	sif_rpc_data.pkt_table = UNCACHED(_packet_buffer);
	sif_rpc_data.pkt_table_len = RPC_PACKET_COUNT;
	sif_rpc_data.unused1 = 0;
	sif_rpc_data.unused2 = 0;
	sif_rpc_data.rdata_table = UNCACHED(_free_buffer);
	sif_rpc_data.rdata_table_len = RPC_PACKET_COUNT;
	sif_rpc_data.client_table = UNCACHED(_free_buffer2);
	sif_rpc_data.client_table_len = RPC_PACKET_COUNT;
	sif_rpc_data.rdata_table_idx = 0;
	sif_rpc_data.pid = 1;

	sceSifAddCmdHandler(SIF_CMDC_RPC_END, _request_end, &sif_rpc_data);
	sceSifAddCmdHandler(SIF_CMDC_RPC_BIND, _request_bind, &sif_rpc_data);
	sceSifAddCmdHandler(SIF_CMDC_RPC_CALL, _request_call, &sif_rpc_data);
	sceSifAddCmdHandler(SIF_CMDC_RPC_RDATA, _request_rdata, &sif_rpc_data);
	EI();

	if (sceSifGetReg(SIF_SYSREG_RPCINIT)) {
		return;
	}
	/* Repeat the RPC handshake only after an IOP reset. */
	init_pkt = (sceSifCmdHdr *)&_packet_buffer[RPC_PACKET_SIZE];
	init_pkt->opt = SIF_INIT_RPC;
	sceSifSendCmd(SIF_CMDC_INIT_CMD, init_pkt, sizeof(sceSifCmdHdr), 0, 0, 0);
	while (!sceSifGetSreg(SIF_SREG_RPCINIT))
		;
	sceSifSetReg(SIF_SYSREG_RPCINIT, 1);
}

void sceSifExitRpc(void)
{
	sceSifExitCmd();
	_sceSifInitCheck = 0;
}

/* Allocates a request slot and assigns an id so a client can detect reuse. */
sceSifRpcPkt *_sceRpcGetPacket(struct rpc_data *rd)
{
	sceSifRpcPkt *pkt;
	int len;
	int pid;
	int i;

	DI();
	len = rd->pkt_table_len;
	pkt = (sceSifRpcPkt *)rd->pkt_table;
	for (i = 0; i < len; i++, pkt = (sceSifRpcPkt *)((u_char *)pkt + RPC_PACKET_SIZE)) {
		if (!(pkt->rec_id & PACKET_F_ALLOC)) {
			pkt->rec_id = (i << PACKET_INDEX_SHIFT) | PACKET_F_TEMP | PACKET_F_ALLOC;
			if (++rd->pid == 1) {
				rd->pid++;
				pid = 1;
			} else {
				pid = rd->pid;
			}
			pkt->rpc_id = pid;
			pkt->pkt_addr = pkt;
			EI();
			return pkt;
		}
	}
	EI();
	return 0;
}

static void _sceRpcFreePacket(sceSifRpcPkt *pkt)
{
	pkt->rpc_id = 0;
	pkt->rec_id &= ~PACKET_F_ALLOC;
}

/* Cycles through the reply slots without waiting for DMA completion. */
static void *_sceRpcGetFPacket(struct rpc_data *rd)
{
	u_char *p;
	int index;

	index = rd->rdata_table_idx % rd->rdata_table_len;
	p = rd->rdata_table + index * RPC_PACKET_SIZE;
	rd->rdata_table_idx = index + 1;
	return p;
}

static void *_sceRpcGetFPacket2(struct rpc_data *rd, int rid)
{
	if (rid < 0 || rid >= rd->client_table_len) {
		return _sceRpcGetFPacket(rd);
	}
	return rd->client_table + rid * RPC_PACKET_SIZE;
}

/* Completes an EE request in the SIF interrupt handler. */
void _request_end(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifClientData *client;

	switch (pkt->u.rend.cid) {
	case SIF_CMDC_RPC_CALL:
		client = pkt->client;
		if (client->func) {
			client->func(client->para);
		}
		break;
	case SIF_CMDC_RPC_BIND:
		client = pkt->client;
		client->serve = pkt->u.rend.server;
		client->buff = pkt->u.rend.buff;
		client->cbuff = pkt->u.rend.cbuff;
		break;
	case SIF_CMDC_RPC_RDATA:
		break;
	}
	client = pkt->client;
	if (client->rpcd.tid >= 0) {
		iSignalSema(client->rpcd.tid);
	}
	_sceRpcFreePacket(client->rpcd.paddr);
	client->rpcd.paddr = 0;
}

/* Sends the requested EE data ahead of the completion packet. */
void _request_rdata(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifRpcPkt *rpkt;

	rpkt = _sceRpcGetFPacket(data);
	rpkt->pkt_addr = pkt->pkt_addr;
	rpkt->client = pkt->client;
	rpkt->u.rend.cid = SIF_CMDC_RPC_RDATA;
	isceSifSendCmd(SIF_CMDC_RPC_END, rpkt, RPC_PACKET_SIZE, pkt->u.rdata.src, pkt->u.rdata.dest, pkt->u.rdata.size);
}

#define RPC_SEND_REQUEST(client, cid, pkt, mode) { \
	struct SemaParam sema; \
	if (!((mode) & SIF_RPCM_NOWAIT)) { \
		sema.initCount = 0; \
		sema.maxCount = 1; \
		(client)->rpcd.tid = CreateSema(&sema); \
		if ((client)->rpcd.tid < 0) { \
			_sceRpcFreePacket((pkt)); \
			return -SIF_RPCE_CSEMA; \
		} \
		if (!sceSifSendCmd((cid), (pkt), RPC_PACKET_SIZE, 0, 0, 0)) { \
			_sceRpcFreePacket((pkt)); \
			DeleteSema((client)->rpcd.tid); \
			return -SIF_RPCE_SENDP; \
		} \
		WaitSema((client)->rpcd.tid); \
		DeleteSema((client)->rpcd.tid); \
	} else { \
		(client)->rpcd.tid = -1; \
		if (!sceSifSendCmd((cid), (pkt), RPC_PACKET_SIZE, 0, 0, 0)) { \
			_sceRpcFreePacket((pkt)); \
			return -SIF_RPCE_SENDP; \
		} \
	} \
}

/* Asks the IOP to copy size bytes from its memory to the EE. */
int sceSifGetOtherData(sceSifReceiveData *rd, void *src, void *dest, int size, u_int mode)
{
	sceSifRpcPkt *pkt;

	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	rd->rpcd.paddr = pkt;
	rd->rpcd.pid = pkt->rpc_id;
	pkt->u.rdata.src = src;
	pkt->u.rdata.dest = dest;
	pkt->u.rdata.size = size;
	pkt->pkt_addr = pkt; /* redundant as written */
	pkt->client = (sceSifClientData *)rd;

	RPC_SEND_REQUEST(rd, SIF_CMDC_RPC_RDATA, pkt, mode);
	return 0;
}

/* Searches the registered servers on every queue, including idle servers. */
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
	return 0;
}

/* Replies with a null server if the IOP needs to retry the bind. */
void _request_bind(void *packet, void *data)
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
		rend->u.rend.server = 0;
		rend->u.rend.buff = 0;
		rend->u.rend.cbuff = 0;
	} else {
		rend->u.rend.server = sd;
		rend->u.rend.buff = sd->buff;
		rend->u.rend.cbuff = sd->cbuff;
	}
	isceSifSendCmd(SIF_CMDC_RPC_END, rend, RPC_PACKET_SIZE, 0, 0, 0);
}

/* Can succeed with no server. Check bd->serve after completion. */
int sceSifBindRpc(sceSifClientData *bd, u_int request, u_int mode)
{
	sceSifRpcPkt *pkt;

	bd->command = 0;
	bd->serve = 0;
	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	bd->rpcd.paddr = pkt;
	bd->rpcd.pid = pkt->rpc_id;
	pkt->u.bind.sid = request;
	pkt->pkt_addr = pkt; /* redundant as written */
	pkt->client = bd;

	RPC_SEND_REQUEST(bd, SIF_CMDC_RPC_BIND, pkt, mode);
	return 0;
}

/* Queues the call on the server itself. Each server can hold only one pending call. */
void _request_call(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifServeData *sd = pkt->u.call.server;
	sceSifQueueData *qd = sd->base;

	if (qd->start == 0) {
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

/* Requests an RPC_END interrupt for a waiter or callback, a DMA reply for polling. */
int sceSifCallRpc(sceSifClientData *bd, u_int fno, u_int mode, void *send, int ssize, void *receive, int rsize,
    sceSifEndFunc end_function, void *end_param)
{
	sceSifRpcPkt *pkt;
	struct SemaParam sema;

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

	if (!(mode & SIF_RPCM_NOWBDC)) {
		if (send == receive) {
			sceSifWriteBackDCache(send, ssize < rsize ? rsize : ssize);
		} else {
			if (ssize > 0) {
				sceSifWriteBackDCache(send, ssize);
			}
			if (rsize > 0) {
				sceSifWriteBackDCache(receive, rsize);
			}
		}
	}

	if (mode & SIF_RPCM_NOWAIT) {
		if (!end_function) {
			pkt->u.call.rmode = RPC_REPLY_DMA;
		} else {
			pkt->u.call.rmode = RPC_REPLY_CMD;
		}
		bd->rpcd.tid = -1;
		if (sceSifSendCmd(SIF_CMDC_RPC_CALL, pkt, RPC_PACKET_SIZE, send, bd->buff, ssize)) {
			return 0;
		}
		_sceRpcFreePacket(pkt);
		return -SIF_RPCE_SENDP;
	}

	sema.initCount = 0;
	sema.maxCount = 1;
	bd->rpcd.tid = CreateSema(&sema);
	if (bd->rpcd.tid < 0) {
		_sceRpcFreePacket(pkt);
		return -SIF_RPCE_CSEMA;
	}
	pkt->u.call.rmode = RPC_REPLY_CMD;
	if (!sceSifSendCmd(SIF_CMDC_RPC_CALL, pkt, RPC_PACKET_SIZE, send, bd->buff, ssize)) {
		DeleteSema(bd->rpcd.tid);
		_sceRpcFreePacket(pkt);
		return -SIF_RPCE_SENDP;
	}
	WaitSema(bd->rpcd.tid);
	DeleteSema(bd->rpcd.tid);
	return 0;
}

/* Returns nonzero while the request still owns its packet slot. */
int sceSifCheckStatRpc(sceSifRpcData *cd)
{
	sceSifRpcPkt *pkt = cd->paddr;

	if (pkt == 0 || cd->pid != pkt->rpc_id || !(pkt->rec_id & PACKET_F_ALLOC)) {
		return 0;
	}
	return 1;
}

/* Associates a queue with the thread to wake when a request arrives. */
void sceSifSetRpcQueue(sceSifQueueData *qd, int key)
{
	sceSifQueueData *q;

	DI();
	qd->key = key;
	qd->active = 0;
	qd->link = 0;
	qd->start = 0;
	qd->end = 0;
	qd->next = 0;
	if (!sif_rpc_data.active_queue) {
		sif_rpc_data.active_queue = qd;
	} else {
		for (q = sif_rpc_data.active_queue; q->next; q = q->next)
			;
		q->next = qd;
	}
	EI();
}

void sceSifRegisterRpc(sceSifServeData *sd, u_int command, sceSifRpcFunc func, void *buff, sceSifRpcFunc cfunc,
    void *cbuff, sceSifQueueData *qd)
{
	sceSifServeData *s;

	DI();
	sd->next = 0;
	sd->link = 0;
	sd->command = command;
	sd->func = func;
	sd->buff = buff;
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
	EI();
}

sceSifServeData *sceSifRemoveRpc(sceSifServeData *sd, sceSifQueueData *qd)
{
	sceSifServeData *s;

	DI();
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
	EI();
	return s;
}

sceSifQueueData *sceSifRemoveRpcQueue(sceSifQueueData *qd)
{
	sceSifQueueData *q;

	DI();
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
	EI();
	return q;
}

sceSifServeData *sceSifGetNextRequest(sceSifQueueData *qd)
{
	sceSifServeData *sd;

	DI();
	sd = qd->start;
	if (!sd) {
		qd->active = 0;
	} else {
		qd->active = 1;
		qd->start = sd->next; /* NOTE: bug: a stale link can replay an earlier request */
	}
	EI();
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

	size = 0;
	rec = sd->func(sd->fno, sd->buff, sd->size);
	if (rec) {
		size = sd->rsize;
	}
	if (sd->size > 0) {
		sceSifWriteBackDCache(sd->buff, sd->size);
	}
	if (size > 0) {
		sceSifWriteBackDCache(rec, size);
	}

	DI();
	if (sd->rid & PACKET_F_TEMP) {
		pkt = _sceRpcGetFPacket2(&sif_rpc_data, sd->rid >> PACKET_INDEX_SHIFT);
	} else {
		pkt = _sceRpcGetFPacket(&sif_rpc_data);
	}
	EI();

	pkt->client = sd->client;
	pkt->u.rend.cid = SIF_CMDC_RPC_CALL;

	if (sd->rmode != RPC_REPLY_DMA) {
		while (!sceSifSendCmd(SIF_CMDC_RPC_END, pkt, RPC_PACKET_SIZE, rec, sd->receive, size))
			;
		return;
	}

	/* DMA clears the allocation bit in the polling client's request slot. */
	pkt->rpc_id = 0;
	pkt->rec_id = 0;
	count = 0;
	if (size > 0) {
		count = 1;
		dmat[0].data = (u_int)rec;
		dmat[0].addr = (u_int)sd->receive;
		dmat[0].size = size;
		dmat[0].mode = 0;
	}
	dmat[count].data = (u_int)pkt;
	dmat[count].addr = (u_int)sd->paddr;
	dmat[count].size = RPC_PACKET_SIZE;
	dmat[count].mode = 0;
	count++;
	do {
		dma_id = sceSifSetDma(dmat, count);
		if (!dma_id) {
			delay = SIF_RETRY_DELAY;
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
