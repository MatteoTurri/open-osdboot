/* The interface of RMMAN: its library, and the SIF RPC through which the EE uses it. */

#ifndef RMMAN_H
#define RMMAN_H

#include <types.h>
#include <rmcommon.h>

#define RMMAN_RPC_ID                0x80000c00

/* the RPC functions */
#define RMMAN_RPCFUNC_END           1
#define RMMAN_RPCFUNC_INIT          3
#define RMMAN_RPCFUNC_CLOSE         4
#define RMMAN_RPCFUNC_OPEN          5
#define RMMAN_RPCFUNC_VERSION       7

/* a request of the EE, which also carries the reply */
struct rm_rpc_packet {
	int command;                /* RMMAN_RPCFUNC_* */
	int port;
	int slot;
	int result;
	void *addr;                 /* OPEN: the EE buffer of the data */
	int stat;                   /* OPEN: cleared */
	u_char pad[104];
};

/* the record sent to the EE at each frame */
struct rm_ee_data {
	u_char data[RM_DATA_SIZE];  /* the receiver's last reply */
	u_int frame;
	int unused_24;              /* unused, but part of the layout */
	int connected;
	int state;                  /* RM_STATE_* */
};

int rmmanInit(void);
int rmmanOpen(int port, int slot, void *addr, int *stat);
int rmmanClose(int port, int slot);
int rmmanEnd(void);
int rm_version(void);
int rm_rpc_start(void);

#endif /* RMMAN_H */
