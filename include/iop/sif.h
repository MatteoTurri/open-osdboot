/* sifman: DMA transfers between the IOP and the EE. */

#ifndef IOP_SIF_H
#define IOP_SIF_H

#include <types.h>

/* a transfer: from data (IOP) to addr (EE) */
typedef struct {
	u_int data;
	u_int addr;
	u_int size;
	u_int mode;
} sceSifDmaData;

/* sceSifDmaData.mode, and the mode of sceSifDma*Transfer */
#define SIF_DMA_TO_EE       0x01
#define SIF_DMA_INT_I       0x02    /* an interrupt on the IOP at the end of the transfer */
#define SIF_DMA_INT_O       0x04    /* an interrupt on the EE */
#define SIF_DMA_BSN         0x10

typedef void (*sceSifDmaCallback)(void *data);

/* SIFCMD imports the shutdown entry of sifman under this name. */
void sifman_shutdown(void);
void sceSifDma2Init(void);
void sceSifInit(void);
int sceSifCheckInit(void);
u_int sceSifSetDma(sceSifDmaData *sdd, int len);
u_int sceSifSetDmaIntr(sceSifDmaData *sdd, int len, sceSifDmaCallback func, void *data);
void sceSifSetDChain(void);
int sceSifDmaStat(u_int id);
/* the four members of a sceSifDmaData, passed by value */
void sceSifSetOneDma(u_int data, u_int addr, u_int size, u_int mode);
void sceSifSendSync(void);
int sceSifIsSending(void);
void sceSifDma0Transfer(void *addr, u_int size, int mode);
void sceSifDma0Sync(void);
int sceSifDma0Sending(void);
void sceSifDma1Transfer(void *addr, u_int size, int mode);
void sceSifDma1Sync(void);
int sceSifDma1Sending(void);
void sceSifDma2Transfer(void *addr, u_int size, int mode);
void sceSifDma2Sync(void);
int sceSifDma2Sending(void);
void sceSifSetDmaIntrHandler(sceSifDmaCallback handler, void *data);
void sceSifResetDmaIntrHandler(void);

/* the flags of the IOP to the EE (SMFLAG) and of the EE to the IOP (MSFLAG) */
#define SIF_STAT_SIFINIT    0x10000     /* the SIF is set up */
#define SIF_STAT_CMDINIT    0x20000     /* the SIF commands are set up */
#define SIF_STAT_BOOTEND    0x40000     /* the IOP has booted */

u_int sceSifGetMSFlag(void);
u_int sceSifSetMSFlag(u_int val);
u_int sceSifGetSMFlag(void);
u_int sceSifSetSMFlag(u_int val);
u_int sceSifGetMainAddr(void);
u_int sceSifGetSubAddr(void);
u_int sceSifSetSubAddr(u_int addr);
void sceSifIntrMain(void);

#endif /* IOP_SIF_H */
