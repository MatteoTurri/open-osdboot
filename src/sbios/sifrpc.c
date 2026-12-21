/* SIF RPC over the command channel. Clients can request a completion callback
 * or poll their packet. A server queue can notify the kernel on arrival. */

#include "sifrpc.h"

#ifdef SIFRPC_DEBUG
#define DPRINTF(args)   printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define RPC_PACKET_SIZE     64
#define RPC_PACKET_COUNT    32

#define PACKET_F_ALLOC      0x01
#define PACKET_F_TEMP       0x04    /* the reply goes to the slot of the request */
#define PACKET_INDEX_SHIFT  16      /* the slot of the packet, in rec_id */

struct rpc_data {
	int pid;                    /* id of the last packet given out */
	u_char *pkt_table;          /* requests to the IOP */
	int pkt_table_len;
	int unused1; /* unused, but part of the layout */
	int unused2; /* unused, but part of the layout */
	u_char *rdata_table;        /* replies to the IOP */
	int rdata_table_len;
	u_char *client_table; /* replies indexed by the request slot */
	int client_table_len;
	int rdata_table_idx;
	sceSifQueueData *active_queue;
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

int sceSifInitRpc(void)
{
	u_int flags;

	if (_sceSifInitCheck) {
		return 0;
	}
	_sceSifInitCheck = 1;
	if (sceSifInitCmd() < 0) {
		return -1;
	}

	DI(flags);
	sif_rpc_data.pkt_table = (u_char *)KSEG1ADDR(_packet_buffer);
	sif_rpc_data.pkt_table_len = RPC_PACKET_COUNT;
	sif_rpc_data.unused1 = 0;
	sif_rpc_data.unused2 = 0;
	sif_rpc_data.rdata_table = (u_char *)KSEG1ADDR(_free_buffer);
	sif_rpc_data.rdata_table_len = RPC_PACKET_COUNT;
	sif_rpc_data.client_table = (u_char *)KSEG1ADDR(_free_buffer2);
	sif_rpc_data.client_table_len = RPC_PACKET_COUNT;
	sif_rpc_data.rdata_table_idx = 0;
	sif_rpc_data.pid = 1;

	sceSifAddCmdHandler(SIF_CMDC_RPC_END, _request_end, &sif_rpc_data);
	sceSifAddCmdHandler(SIF_CMDC_RPC_BIND, _request_bind, &sif_rpc_data);
	sceSifAddCmdHandler(SIF_CMDC_RPC_CALL, _request_call, &sif_rpc_data);
	sceSifAddCmdHandler(SIF_CMDC_RPC_RDATA, _request_rdata, &sif_rpc_data);
	EI(flags);
	return 0;
}

void sceSifExitRpc(void)
{
	sceSifExitCmd();
	_sceSifInitCheck = 0;
}

/* Each allocation gets a new id so clients can detect a reused slot. */
static sceSifRpcPkt *_sceRpcGetPacket(struct rpc_data *rd)
{
	sceSifRpcPkt *pkt;
	u_int flags;
	int pid;
	int i;

	DI(flags);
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
			EI(flags);
			return pkt;
		}
	}
	EI(flags);
	return 0;
}

static void _sceRpcFreePacket(sceSifRpcPkt *pkt)
{
	u_int flags;

	DI(flags);
	pkt->rpc_id = 0;
	pkt->rec_id &= ~PACKET_F_ALLOC;
	EI(flags);
}

/* Replies without a slot number rotate through the shared pool. */
static void *_sceRpcGetFPacket(struct rpc_data *rd)
{
	u_char *p;
	u_int flags;
	int index;

	DI(flags);
	index = rd->rdata_table_idx % rd->rdata_table_len;
	rd->rdata_table_idx = index + 1;
	p = rd->rdata_table + index * RPC_PACKET_SIZE;
	EI(flags);
	return p;
}

/* The reply packet of the request in slot rid, or the next one in turn when
 * rid is not a slot; the caller has interrupts disabled. */
static void *_sceRpcGetFPacket2(struct rpc_data *rd, int rid)
{
	u_char *p;
	u_int flags;

	DI(flags);
	if (rid < 0 || rid >= rd->client_table_len) {
		return _sceRpcGetFPacket(rd);
	}
	p = rd->client_table + rid * RPC_PACKET_SIZE;
	EI(flags);
	DPRINTF(("_sceRpcGetFPacket2: rid %d packet %x\n", rid, p));
	return p;
}

/* The IOP has answered a bind, a call or a data request: the client's end
 * function is called once its packet is free. */
static void _request_end(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifClientData *client;
	sceSifClientData *cd;
	sceSifReceiveData *rd;
	sceSifEndFunc func = 0;
	void *para = 0;

	DPRINTF(("_request_end: cid %x\n", pkt->u.rend.cid));
	cd = pkt->client;
	rd = (sceSifReceiveData *)pkt->client;

	switch (pkt->u.rend.cid) {
	default:
		DPRINTF(("_request_end: unknown cid %x\n", pkt->u.rend.cid));
		break;
	case SIF_CMDC_RPC_BIND:
		DPRINTF(("_request_end: bind server %x\n", pkt->u.rend.server));
		cd->serve = pkt->u.rend.server;
		cd->buff = pkt->u.rend.buff;
		cd->cbuff = pkt->u.rend.cbuff;
		/* fall through */
	case SIF_CMDC_RPC_CALL:
		func = cd->func;
		para = cd->para;
		break;
	case SIF_CMDC_RPC_RDATA:
		func = rd->func;
		para = rd->para;
		break;
	}
	DPRINTF(("_request_end: client %x\n", pkt->client));
	client = pkt->client;
	if (client->rpcd.paddr) {
		_sceRpcFreePacket(client->rpcd.paddr);
	}
	client->rpcd.paddr = 0;
	DPRINTF(("_request_end: func %x para %x\n", func, para));
	if (func) {
		func(para);
	}
}

/* The IOP asks for data of the EE. */
static void _request_rdata(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifRpcPkt *rpkt;

	rpkt = _sceRpcGetFPacket(data);
	rpkt->pkt_addr = pkt->pkt_addr;
	rpkt->client = pkt->client;
	rpkt->u.rend.cid = SIF_CMDC_RPC_RDATA;
	isceSifSendCmd(SIF_CMDC_RPC_END, rpkt, RPC_PACKET_SIZE, pkt->u.rdata.src, pkt->u.rdata.dest, pkt->u.rdata.size);
}

int sceSifGetOtherData(sceSifReceiveData *rd, void *src, void *dest, int size, u_int mode, sceSifEndFunc func,
    void *para)
{
	sceSifRpcPkt *pkt;

	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	rd->rpcd.paddr = pkt;
	rd->rpcd.pid = pkt->rpc_id;
	rd->func = func;
	rd->para = para;
	pkt->pkt_addr = pkt;
	pkt->client = (sceSifClientData *)rd;
	pkt->u.rdata.src = src;
	pkt->u.rdata.dest = dest;
	pkt->u.rdata.size = size;
	rd->rpcd.wq = 0;
	if (!sceSifSendCmd(SIF_CMDC_RPC_RDATA, pkt, RPC_PACKET_SIZE, 0, 0, 0)) {
		_sceRpcFreePacket(pkt);
		return -SIF_RPCE_SENDP;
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
	return 0;
}

/* The IOP binds to a server of the EE. */
static void _request_bind(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifRpcPkt *rend;
	sceSifServeData *sd;

	DPRINTF(("_request_bind: sid %x\n", pkt->u.bind.sid));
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

int sceSifBindRpc(sceSifClientData *bd, u_int request, u_int mode, sceSifEndFunc func, void *para)
{
	sceSifRpcPkt *pkt;

	DPRINTF(("sceSifBindRpc: request %x\n", request));
	bd->command = 0;
	bd->serve = 0;
	pkt = _sceRpcGetPacket(&sif_rpc_data);
	if (!pkt) {
		return -SIF_RPCE_GETP;
	}
	bd->rpcd.paddr = pkt;
	bd->rpcd.pid = pkt->rpc_id;
	bd->func = func;
	bd->para = para;
	pkt->pkt_addr = pkt;
	pkt->client = bd;
	pkt->u.bind.sid = request;
	bd->rpcd.wq = 0;
	if (!sceSifSendCmd(SIF_CMDC_RPC_BIND, pkt, RPC_PACKET_SIZE, 0, 0, 0)) {
		_sceRpcFreePacket(pkt);
		return -SIF_RPCE_SENDP;
	}
	return 0;
}

/* Queues the server itself as the pending request before notifying the kernel. */
static void _request_call(void *packet, void *data)
{
	sceSifRpcPkt *pkt = packet;
	sceSifServeData *sd = pkt->u.call.server;
	sceSifQueueData *qd = sd->base;

	DPRINTF(("_request_call: server %x fno %d\n", sd, pkt->u.call.fno));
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
	if (qd->callback) {
		qd->callback(qd->callback_arg);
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
	pkt->pkt_addr = pkt;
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

	/* the server answers with a command only when there is an end function */
	if (!end_function) {
		pkt->u.call.rmode = 0;
	} else {
		pkt->u.call.rmode = 1;
	}
	bd->rpcd.wq = 0;
	if (sceSifSendCmd(SIF_CMDC_RPC_CALL, pkt, RPC_PACKET_SIZE, send, bd->buff, ssize)) {
		return 0;
	}
	_sceRpcFreePacket(pkt);
	return -SIF_RPCE_SENDP;
}

/* Nonzero while the request of cd is still being processed. */
int sceSifCheckStatRpc(sceSifRpcData *cd)
{
	sceSifRpcPkt *pkt;
	u_int flags;
	int ret;

	DI(flags);
	pkt = cd->paddr;
	if (pkt == 0 || cd->pid != pkt->rpc_id || !(pkt->rec_id & PACKET_F_ALLOC)) {
		ret = 0;
	} else {
		ret = 1;
	}
	EI(flags);
	return ret;
}

void sceSifSetRpcQueue(sceSifQueueData *qd, void (*callback)(void *), void *arg)
{
	sceSifQueueData *q;
	u_int flags;

	DI(flags);
	qd->active = 0;
	qd->link = 0;
	qd->start = 0;
	qd->end = 0;
	qd->next = 0;
	qd->callback = callback;
	qd->callback_arg = arg;
	if (!sif_rpc_data.active_queue) {
		sif_rpc_data.active_queue = qd;
	} else {
		for (q = sif_rpc_data.active_queue; q->next; q = q->next)
			;
		q->next = qd;
	}
	EI(flags);
}

void sceSifRegisterRpc(sceSifServeData *sd, u_int command, sceSifRpcFunc func, void *buff, sceSifRpcFunc cfunc,
    void *cbuff, sceSifQueueData *qd)
{
	sceSifServeData *s;
	u_int flags;

	DI(flags);
	sd->command = command;
	sd->func = func;
	sd->buff = buff;
	sd->next = 0;
	sd->link = 0;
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
	EI(flags);
}

sceSifServeData *sceSifRemoveRpc(sceSifServeData *sd, sceSifQueueData *qd)
{
	sceSifServeData *s;
	u_int flags;

	DI(flags);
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
	EI(flags);
	return s;
}

sceSifQueueData *sceSifRemoveRpcQueue(sceSifQueueData *qd)
{
	sceSifQueueData *q;
	u_int flags;

	DI(flags);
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
	EI(flags);
	return q;
}

sceSifServeData *sceSifGetNextRequest(sceSifQueueData *qd)
{
	sceSifServeData *sd;
	u_int flags;

	DI(flags);
	sd = qd->start;
	if (!sd) {
		qd->active = 0;
	} else {
		qd->active = 1;
		qd->start = sd->next;
	}
	EI(flags);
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
	u_int flags;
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

	DI(flags);
	if (sd->rid & PACKET_F_TEMP) {
		pkt = _sceRpcGetFPacket2(&sif_rpc_data, sd->rid >> PACKET_INDEX_SHIFT);
	} else {
		pkt = _sceRpcGetFPacket(&sif_rpc_data);
	}
	EI(flags);

	pkt->client = sd->client;
	pkt->u.rend.cid = SIF_CMDC_RPC_CALL;

	if (sd->rmode) {
		/* the IOP uses RPC_END to wake a waiting thread or run a callback */
		while (!sceSifSendCmd(SIF_CMDC_RPC_END, pkt, RPC_PACKET_SIZE, rec, sd->receive, size))
			;
		return;
	}

	/* Overwrite the request by DMA to clear its allocation bit for polling. */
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
			delay = 0x100000;
			while (delay--)
				;
		}
	} while (!dma_id);
}

/*
 * The SBIOS calls
 */

int sbcall_sifinitrpc(void *arg)
{
	return sceSifInitRpc();
}

int sbcall_sifexitrpc(void *arg)
{
	sceSifExitRpc();
	return 0;
}

int sbcall_sifgetotherdata(struct sb_sifgetotherdata_arg *arg)
{
	return sceSifGetOtherData(arg->rd, arg->src, arg->dest, arg->size, arg->mode, arg->func, arg->para);
}

int sbcall_sifbindrpc(struct sb_sifbindrpc_arg *arg)
{
	return sceSifBindRpc(arg->bd, arg->command, arg->mode, arg->func, arg->para);
}

int sbcall_sifcallrpc(struct sb_sifcallrpc_arg *arg)
{
	return sceSifCallRpc(arg->bd, arg->fno, arg->mode, arg->send, arg->ssize, arg->receive, arg->rsize, arg->func,
	    arg->para);
}

int sbcall_sifcheckstatrpc(struct sb_sifcheckstatrpc_arg *arg)
{
	return sceSifCheckStatRpc(arg->cd);
}

int sbcall_sifsetrpcqueue(struct sb_sifsetrpcqueue_arg *arg)
{
	sceSifSetRpcQueue(arg->pSrqd, arg->callback, arg->arg);
	return 0;
}

int sbcall_sifregisterrpc(struct sb_sifregisterrpc_arg *arg)
{
	sceSifRegisterRpc(arg->pr, arg->command, arg->func, arg->buff, arg->cfunc, arg->cbuff, arg->pq);
	return 0;
}

int sbcall_sifremoverpc(struct sb_sifremoverpc_arg *arg)
{
	return (int)sceSifRemoveRpc(arg->pr, arg->pq);
}

int sbcall_sifremoverpcqueue(struct sb_sifremoverpcqueue_arg *arg)
{
	return (int)sceSifRemoveRpcQueue(arg->pSrqd);
}

int sbcall_sifgetnextrequest(struct sb_sifgetnextrequest_arg *arg)
{
	return (int)sceSifGetNextRequest(arg->qd);
}

int sbcall_sifexecrequest(struct sb_sifexecrequest_arg *arg)
{
	sceSifExecRequest(arg->rdp);
	return 0;
}
