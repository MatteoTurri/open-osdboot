/* SIF commands between the EE and the IOP. */

#ifndef SCE_SIFCMD_H
#define SCE_SIFCMD_H

#include <eetypes.h>

#define SIF_CMDI_SYSTEM         0x80000000  /* a system command, not one of the user's */

typedef struct {
	u_int psize : 8;      /* size of the packet, 16 to 16 * 7 */
	u_int dsize : 24;     /* size of the extra data sent before it */
	u_int daddr;        /* where the extra data goes */
	u_int fcode;        /* command */
	u_int opt;
} sceSifCmdHdr;

typedef void (*sceSifCmdHandler)(void *, void *);

typedef struct {
	sceSifCmdHandler func;
	void *data;
} sceSifCmdData;

/* SIF registers: sceSifGetReg/sceSifSetReg */
#define SIF_MSCOM               1
#define SIF_SMCOM               2
#define SIF_MSFLG               3
#define SIF_SMFLG               4
#define SIF_SYSREG_SUBADDR      0x80000000
#define SIF_SYSREG_MAINADDR     0x80000001
#define SIF_SYSREG_RPCINIT      0x80000002

/* SIF_SMFLG bits */
#define SIF_STAT_SIFINIT        0x10000
#define SIF_STAT_CMDINIT        0x20000
#define SIF_STAT_BOOTEND        0x40000

/* sceSifDmaData.mode */
#define SIF_DMA_INT_O           0x04
#define SIF_DMA_ERT             0x40

/* system commands */
#define SIF_CMDC_CHANGE_SADDR   (SIF_CMDI_SYSTEM | 0x00000000)
#define SIF_CMDC_SET_SREG       (SIF_CMDI_SYSTEM | 0x00000001)
#define SIF_CMDC_INIT_CMD       (SIF_CMDI_SYSTEM | 0x00000002)
#define SIF_CMDC_RESET_CMD      (SIF_CMDI_SYSTEM | 0x00000003)
#define SIF_CMDC_RPC_END        (SIF_CMDI_SYSTEM | 0x00000008)
#define SIF_CMDC_RPC_BIND       (SIF_CMDI_SYSTEM | 0x00000009)
#define SIF_CMDC_RPC_CALL       (SIF_CMDI_SYSTEM | 0x0000000a)
#define SIF_CMDC_RPC_RDATA      (SIF_CMDI_SYSTEM | 0x0000000c)

/* send modes */
#define SIF_CMDM_INTR           0x01    /* called with interrupts disabled */
#define SIF_CMDM_TAG            0x02
#define SIF_CMDM_WBDC           0x04    /* write back the extra data first */

typedef struct {
	sceSifCmdHdr chdr;
	void *newaddr;
} sceSifCmdCSData;

typedef struct {
	sceSifCmdHdr chdr;
	int rno;
	u_int value;
} sceSifCmdSRData;

/* the reset of the IOP, with the argument of its boot loader */
typedef struct {
	sceSifCmdHdr chdr;
	int size;
	int flag;
	char arg[80];
} sceSifCmdResetData;

void sceSifInitCmd(void);
void sceSifExitCmd(void);
u_int sceSifGetSreg(int rno);
u_int sceSifSetSreg(int rno, u_int value);
void *sceSifGetDataTable(void);
sceSifCmdData *sceSifSetCmdBuffer(sceSifCmdData *db, int size);
sceSifCmdData *sceSifSetSysCmdBuffer(sceSifCmdData *db, int size);
void sceSifAddCmdHandler(u_int pos, sceSifCmdHandler f, void *data);
void sceSifRemoveCmdHandler(u_int pos);
u_int sceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size);
u_int isceSifSendCmd(u_int cid, void *pp, int ps, void *src, void *dest, int size);

#endif /* SCE_SIFCMD_H */
