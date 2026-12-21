/* The interface of RMMAN2: its library, and the SIF RPC through which the EE uses it. */

#ifndef RMMAN2_H
#define RMMAN2_H

#include <types.h>
#include <rmcommon.h>

#define RMMAN2_RPC_ID               0x80000c01

/* the RPC functions */
#define RMMAN2_RPCFUNC_END          1
#define RMMAN2_RPCFUNC_INIT         2
#define RMMAN2_RPCFUNC_CLOSE        3
#define RMMAN2_RPCFUNC_OPEN         4
#define RMMAN2_RPCFUNC_VERSION      5
#define RMMAN2_RPCFUNC_IRFEATURE    6
#define RMMAN2_RPCFUNC_IGNORE       7

/* a request of the EE, which also carries the reply */
struct rm2_rpc_packet {
	int command;                /* RMMAN2_RPCFUNC_* */
	int result;
	union {
		void *addr;             /* OPEN: the EE buffer of the data */
		u_char feature;         /* IRFEATURE: the reply */
		u_char mode;            /* IGNORE */
	} u;
	int stat;                   /* OPEN: cleared */
	u_char pad[112];            /* the packet is 128 bytes */
};

/* the record sent to the EE at each frame */
struct rm2_ee_data {
	u_char data[RM_DATA_SIZE];  /* the receiver's last reply */
	int connected;
	int state;                  /* RM_STATE_* */
	/* SBIOS defines this word as req_state. */
	int unused_28;              /* unused, but part of the layout */
	u_int frame;
};

int rmmanInit(void);
int rmmanOpen(void *addr, int *stat);
int rmmanClose(void);
int rmmanEnd(void);
int rm_version(void);
int rm_get_irfeature(u_char *feature);
int rm_ignore(int mode);
int rm_rpc_start(void);

#endif /* RMMAN2_H */
