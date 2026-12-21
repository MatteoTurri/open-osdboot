/* PADMAN: the driver of the controllers on the ports of SIO2. */

#ifndef PADMAN_H
#define PADMAN_H

#include <types.h>

/* the functions of the library padman, and the ones only the RPC server calls */
int padInit(void *pad_area);
int padEnd(void);
int padPortOpen(int port, int slot, int pad_area_ee_addr, u_int *buf);
int padPortClose(int port, int slot, int wait);
int padInfoAct(int port, int slot, int act, int val);
int padInfoComb(int port, int slot, int listno, int offs);
int padInfoMode(int port, int slot, int term, int offs);
int padSetMainMode(int port, int slot, int mode, int lock);
int padSetActDirect(int port, int slot, u_char *data);
int padSetActAlign(int port, int slot, u_char *data);
int padGetButtonMask(int port, int slot);
int padSetButtonInfo(int port, int slot, u_int info);
int padSetVrefParam(int port, int slot, u_char *vparam);
int padGetPortMax(void);
int padGetSlotMax(int port);
int padGetModVersion(void);
int padSetMode(int mode);
int padSetupEEButtonData(int port, int slot, u_char *data);
int padGetModeConfig(int port, int slot);

int InitRpcServers(int prio);

#endif /* PADMAN_H */
