/* Remote control arguments for SBIOS calls 208 to 218. */

#ifndef SBIOS_REMOCON_H
#define SBIOS_REMOCON_H

#include "sifrpc.h"

/* Both receivers alternate between two DMA records. */
#define RM_DMA_RECORD       128
#define RM_DATA_SIZE        32
#define RM_STATE_EXECCMD    2
#define RM_RSTATE_BUSY      2

#define RM_CALL(client, pkt, end, arg) \
    sceSifCallRpc(client, 0, SIF_RPCM_NOWAIT, pkt, sizeof(*(pkt)), pkt, sizeof(*(pkt)), end, arg)

/* calls through RMMAN and RMMAN2: arguments in sbr_common_arg.arg */

struct sbr_remocon_init_arg {
	int mode;                   /* unused, but part of the layout */
};

struct sbr_remocon_portopen_arg {
	int port;
	int slot;
};

struct sbr_remocon2_feature_arg {
	unsigned char feature;
};

/* synchronous reads of the latest receiver data */

struct sb_remocon_read_arg {
	int port;
	int slot;
	int len;
	unsigned char *buf;
};

#endif /* SBIOS_REMOCON_H */
