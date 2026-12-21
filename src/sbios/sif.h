/* SIF commands of the SBIOS, and the arguments of the SBIOS calls 16 to 42. */

#ifndef SBIOS_SIF_H
#define SBIOS_SIF_H

#include "sbios.h"

typedef unsigned int u_long128 __attribute__((mode(TI)));

/* The SIF DMA functions disable interrupts themselves: the names the SCE
 * libraries use in interrupt handlers are the same functions. */
u_int isceSifSetDma(sceSifDmaData *sdd, int len) __asm__("sceSifSetDma");
void isceSifSetDChain(void) __asm__("sceSifSetDChain");

void sceSifWriteBackDCache(void *ptr, int size);

/* the system registers of sceSifGetReg/sceSifSetReg */
#define SIF_SYSREG_SUBADDR      (SIF_REG_ID_SYSTEM | 0)
#define SIF_SYSREG_MAINADDR     (SIF_REG_ID_SYSTEM | 1)
#define SIF_SYSREG_RPCINIT      (SIF_REG_ID_SYSTEM | 2)

/*
 * SIF commands
 */

#define SIF_CMDI_SYSTEM         0x80000000  /* a system command, not one of the user's */

typedef struct {
	u_int psize : 8;      /* packet size in bytes */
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

/* SIF_SMFLG bits set by the IOP */
#define SIF_STAT_SIFINIT 0x10000
#define SIF_STAT_CMDINIT 0x20000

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

typedef struct {
	sceSifCmdHdr chdr;
	int size;
	int flag;
	char arg[80];
} sceSifCmdResetData;

int sceSifInitCmd(void);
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
void _sceSifCmdIntrHdlr(int ch);

/* Kernel arguments for SIF DMA and commands. */

struct sb_sifsetdma_arg {
	void *sdd;
	int len;
};

struct sb_sifdmastat_arg {
	int id;
};

struct sb_sifsendcmd_arg {
	u_int fid;
	void *pp;
	int ps;
	void *src;
	void *dest;
	int size;
};

struct sb_sifaddcmdhandler_arg {
	u_int fid;
	void *func;
	void *data;
};

struct sb_sifremovecmdhandler_arg {
	u_int fid;
};

struct sb_sifsetcmdbuffer_arg {
	void *db;
	int size;
};

#endif /* SBIOS_SIF_H */
