/* SIF RPC client and server state shared with the kernel, and calls 48 to 59. */

#ifndef SBIOS_SIFRPC_H
#define SBIOS_SIFRPC_H

#include "sif.h"

typedef void (*sceSifEndFunc)(void *);
typedef void *(*sceSifRpcFunc)(u_int fno, void *buff, int size);

typedef struct _sif_rpc_data {
	void *paddr;                /* the request packet */
	u_int pid;                  /* its id */
	struct wait_queue *wq;      /* kernel wait queue */
	u_int mode;
} sceSifRpcData;

typedef struct _sif_client_data {
	struct _sif_rpc_data rpcd;
	u_int command;
	void *buff;
	void *cbuff;
	sceSifEndFunc func;
	void *para;
	struct _sif_serve_data *serve;
} sceSifClientData;

typedef struct _sif_receive_data {
	struct _sif_rpc_data rpcd;
	void *src;
	void *dest;
	int size;
	sceSifEndFunc func;
	void *para;
} sceSifReceiveData;

typedef struct _sif_serve_data {
	u_int command;
	sceSifRpcFunc func;
	void *buff;
	int size;
	sceSifRpcFunc cfunc;
	void *cbuff;
	int csize;
	sceSifClientData *client;
	void *paddr;
	u_int fno;
	void *receive;
	int rsize;
	int rmode; /* nonzero for an RPC_END reply */
	u_int rid;
	struct _sif_serve_data *link; /* next registered server */
	struct _sif_serve_data *next; /* next pending request */
	struct _sif_queue_data *base;
} sceSifServeData;

typedef struct _sif_queue_data {
	int active;
	struct _sif_serve_data *link;
	struct _sif_serve_data *start;
	struct _sif_serve_data *end;
	struct _sif_queue_data *next;
	struct wait_queue *waitq;           /* kernel wait queue */
	void (*callback)(void *);           /* called when a request comes in */
	void *callback_arg;
} sceSifQueueData;

/* a packet of the RPC protocol, in a slot of 64 bytes */
typedef struct _sif_rpc_pkt {
	sceSifCmdHdr chdr;
	u_int rec_id; /* slot in the upper half, flags in the lower half */
	void *pkt_addr; /* address on the requesting side */
	u_int rpc_id; /* distinguishes successive uses of the same slot */
	sceSifClientData *client;   /* the sceSifReceiveData of a data request */
	union {
		struct {                /* SIF_CMDC_RPC_END */
			u_int cid;
			sceSifServeData *server;
			void *buff;
			void *cbuff;
		} rend;
		struct {                /* SIF_CMDC_RPC_RDATA */
			void *src;
			void *dest;
			int size;
		} rdata;
		struct {                /* SIF_CMDC_RPC_BIND */
			u_int sid;
		} bind;
		struct {                /* SIF_CMDC_RPC_CALL */
			u_int fno;
			int ssize;
			void *receive;
			int rsize;
			int rmode; /* nonzero for an RPC_END reply */
			sceSifServeData *server;
		} call;
	} u;
} sceSifRpcPkt;

#define SIF_RPCM_NOWAIT 0x01
#define SIF_RPCM_NOWBDC 0x02    /* the caller has written back the buffers */

#define SIF_RPCE_GETP   1       /* no free packet */
#define SIF_RPCE_SENDP  2       /* the command could not be sent */

int sceSifInitRpc(void);
void sceSifExitRpc(void);
int sceSifGetOtherData(sceSifReceiveData *rd, void *src, void *dest, int size, u_int mode, sceSifEndFunc func,
    void *para);
int sceSifBindRpc(sceSifClientData *bd, u_int request, u_int mode, sceSifEndFunc func, void *para);
int sceSifCallRpc(sceSifClientData *bd, u_int fno, u_int mode, void *send, int ssize, void *receive, int rsize,
    sceSifEndFunc end_function, void *end_param);
int sceSifCheckStatRpc(sceSifRpcData *cd);
void sceSifSetRpcQueue(sceSifQueueData *qd, void (*callback)(void *), void *arg);
void sceSifRegisterRpc(sceSifServeData *sd, u_int command, sceSifRpcFunc func, void *buff, sceSifRpcFunc cfunc,
    void *cbuff, sceSifQueueData *qd);
sceSifServeData *sceSifRemoveRpc(sceSifServeData *sd, sceSifQueueData *qd);
sceSifQueueData *sceSifRemoveRpcQueue(sceSifQueueData *qd);
sceSifServeData *sceSifGetNextRequest(sceSifQueueData *qd);
void sceSifExecRequest(sceSifServeData *sd);

/* Kernel arguments for SIF RPC. */

struct sb_sifgetotherdata_arg {
	void *rd;
	void *src;
	void *dest;
	int size;
	u_int mode;
	void *func;
	void *para;
};

struct sb_sifbindrpc_arg {
	void *bd;
	u_int command;
	u_int mode;
	void *func;
	void *para;
};

struct sb_sifcallrpc_arg {
	void *bd;
	u_int fno;
	u_int mode;
	void *send;
	int ssize;
	void *receive;
	int rsize;
	void *func;
	void *para;
};

struct sb_sifcheckstatrpc_arg {
	void *cd;
};

struct sb_sifsetrpcqueue_arg {
	void *pSrqd;
	void *callback;
	void *arg;
};

struct sb_sifregisterrpc_arg {
	void *pr;
	u_int command;
	void *func;
	void *buff;
	void *cfunc;
	void *cbuff;
	void *pq;
};

struct sb_sifremoverpc_arg {
	void *pr;
	void *pq;
};

struct sb_sifremoverpcqueue_arg {
	void *pSrqd;
};

struct sb_sifgetnextrequest_arg {
	void *qd;
};

struct sb_sifexecrequest_arg {
	void *rdp;
};

/* Asynchronous device calls pass their own arguments in arg. */

struct sbr_common_arg {
	int result;
	void *arg;
	void (*func)(void *, int);
	void *para;
};

#define SBR_RESULT(arg, res) \
    do { (arg)->result = (res); (arg)->func((arg)->para, (arg)->result); } while (0)

#endif /* SBIOS_SIFRPC_H */
