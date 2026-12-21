/* PADMAN: the transfers with the controllers. */

#ifndef PADDATA_H
#define PADDATA_H

#include <types.h>

#define PAD_BUFFER_SIZE 32
#define PAD_ERROR_LIMIT 10
#define PAD_ERR_NO_REPLY 1
#define PAD_ERR_SLOT PAD_ERROR_LIMIT  /* forces a new controller query */

#define PAD_NPORTS          2       /* the controller ports */
#define PAD_NSLOTS          4       /* the slots of a multitap */

void pdReset(void);
int pdSetActive(u_int port, u_int slot, int active);
int pdIsActive(u_int port, u_int slot);
int pdSetStat70bit(u_int port, u_int slot, int val);
int pdGetStat70bit(u_int port, u_int slot);
int pdTransfer(void);
int pdSetCtrl1(u_int port, u_int slot, u_int ctrl);
int pdSetCtrl2(u_int port, u_int slot, u_int ctrl);
int pdSetRegData(u_int port, u_int slot, u_int reg_data);
int pdGetError(u_int port, u_int slot);
int pdSetInSize(u_int port, u_int slot, int size);
int pdSetInBuffer(u_int port, u_int slot, int size, u_char *buf);
int pdSetOutSize(u_int port, u_int slot, int size);
int pdGetOutBuffer(u_int port, u_int slot, int size, u_char *buf);
int setupReadData(u_int port, u_int slot, u_int stat70bit);
int pdCheckConnection(u_int port, u_int slot);

#endif /* PADDATA_H */
