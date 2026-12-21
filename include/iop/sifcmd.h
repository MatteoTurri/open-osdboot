/* sifcmd: SIF commands between the IOP and the EE. */

#ifndef IOP_SIFCMD_H
#define IOP_SIFCMD_H

#include <types.h>
#include <sif.h>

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

/* system commands */
#define SIF_INIT_CMD            0       /* INIT_CMD option for command setup */
#define SIF_INIT_RPC            1       /* INIT_CMD option for RPC setup */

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
#define SIF_CMDM_FUNC           0x08    /* call a function once the packet has gone */

typedef struct {
	sceSifCmdHdr chdr;
	void *newaddr;
} sceSifCmdCSData;

typedef struct {
	sceSifCmdHdr chdr;
	int rno;
	u_int value;
} sceSifCmdSRData;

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
/* the same, calling func(data) once the packet has gone */
u_int sceSifSendCmdIntr(u_int cid, void *pp, int ps, void *src, void *dest, int size, sceSifDmaCallback func,
    void *data);
u_int isceSifSendCmdIntr(u_int cid, void *pp, int ps, void *src, void *dest, int size, sceSifDmaCallback func,
    void *data);
/* a function to call on each SIF1 interrupt, before the packet is handled */
void sceSifSetSif1CB(sceSifDmaCallback func, void *data);
void sceSifClearSif1CB(void);

#endif /* IOP_SIFCMD_H */
