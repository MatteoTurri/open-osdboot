/* SIF remote procedure calls between the EE and the IOP. */

#ifndef SCE_SIFRPC_H
#define SCE_SIFRPC_H

#include <eetypes.h>
#include <sifcmd.h>

typedef void (*sceSifEndFunc)(void *);
typedef void *(*sceSifRpcFunc)(u_int fno, void *buff, int size);

typedef struct _sif_rpc_data {
	void *paddr;
	u_int pid;
	int tid;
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
	int rmode;
	u_int rid;
	struct _sif_serve_data *link;
	struct _sif_serve_data *next;
	struct _sif_queue_data *base;
} sceSifServeData;

typedef struct _sif_queue_data {
	int key;
	int active;
	struct _sif_serve_data *link;
	struct _sif_serve_data *start;
	struct _sif_serve_data *end;
	struct _sif_queue_data *next;
} sceSifQueueData;

/* a packet of the RPC protocol, in a slot of 64 bytes: the header, the
 * client the request belongs to (the sceSifReceiveData of a data request)
 * and the part that depends on the command */
typedef struct _sif_rpc_pkt {
	sceSifCmdHdr chdr;
	u_int rec_id;
	void *pkt_addr;
	u_int rpc_id;
	sceSifClientData *client;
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
			int rmode;
			sceSifServeData *server;
		} call;
	} u;
} sceSifRpcPkt;

#define SIF_RPCM_NOWAIT 0x01
#define SIF_RPCM_NOWBDC 0x02

#define SIF_RPCE_GETP   1       /* no free packet */
#define SIF_RPCE_SENDP  2       /* the command could not be sent */
#define SIF_RPCE_CSEMA  3       /* no semaphore */

void sceSifInitRpc(u_int mode);
void sceSifExitRpc(void);
int sceSifGetOtherData(sceSifReceiveData *rd, void *src, void *dest, int size, u_int mode);
int sceSifBindRpc(sceSifClientData *bd, u_int request, u_int mode);
int sceSifCallRpc(sceSifClientData *bd, u_int fno, u_int mode, void *send, int ssize, void *receive, int rsize,
    sceSifEndFunc end_function, void *end_param);
int sceSifCheckStatRpc(sceSifRpcData *cd);
void sceSifSetRpcQueue(sceSifQueueData *qd, int key);
void sceSifRegisterRpc(sceSifServeData *sd, u_int command, sceSifRpcFunc func, void *buff, sceSifRpcFunc cfunc,
    void *cbuff, sceSifQueueData *qd);
sceSifServeData *sceSifRemoveRpc(sceSifServeData *sd, sceSifQueueData *qd);
sceSifQueueData *sceSifRemoveRpcQueue(sceSifQueueData *qd);
sceSifServeData *sceSifGetNextRequest(sceSifQueueData *qd);
void sceSifExecRequest(sceSifServeData *sd);
void sceSifRpcLoop(sceSifQueueData *qd);

int sceSifInitIopHeap(void);
void *sceSifAllocIopHeap(u_int size);
int sceSifFreeIopHeap(void *addr);
int sceSifLoadIopHeap(const char *name, void *addr);
void *sceSifAllocSysMemory(int type, u_int size, void *addr);
int sceSifFreeSysMemory(void *addr);

#endif /* SCE_SIFRPC_H */
