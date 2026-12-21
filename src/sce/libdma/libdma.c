/* libdma 2300: setup of the EE DMA controller and transfers on its channels. */

#include <stdio.h>
#include <eeregs.h>
#include <libdma.h>

#define DMA_NCHAN           (SCE_DMA_toSPR + 1)
#define DMA_TIMEOUT         0x1000000   /* polls before attempting to stop the channel */
#define DMA_RESET_ENABLE    1
#define DMA_POLL            1
#define DMA_MAX_RCYCLE      6
#define DMA_KEEP_ADDR       ((u_int)-1)

#define DMA_RESET_STATUS    0xff1fU     /* leave SIF0 through SIF2 alone */
#define DMA_RESET_MASK      (DMA_RESET_STATUS << 16)
#define DMA_RCYC_LOW_MASK   (3 << D_CTRL_RCYC_O) /* NOTE: bug: RCYC high bit stays set once raised */
#define DMA_PAUSE_BIT       (1 << 12)
#define DMA_EXPRESS_SHIFT   16
#define DMA_TQWC_SHIFT      16

enum {
	DMA_NORMAL,
	DMA_CHAIN,
	DMA_INTERLEAVE
};

enum {
	DMA_TO_MEM,
	DMA_FROM_MEM
};

/* channel register blocks */
sceDmaChan *dch[DMA_NCHAN] = {
	(sceDmaChan *)D0_CHCR,              /* VIF0 */
	(sceDmaChan *)D1_CHCR,              /* VIF1 */
	(sceDmaChan *)D2_CHCR,              /* GIF */
	(sceDmaChan *)D3_CHCR,              /* fromIPU */
	(sceDmaChan *)D4_CHCR,              /* toIPU */
	(sceDmaChan *)D5_CHCR,              /* SIF0 */
	(sceDmaChan *)D6_CHCR,              /* SIF1 */
	(sceDmaChan *)D7_CHCR,              /* SIF2 */
	(sceDmaChan *)D8_CHCR,              /* fromSPR */
	(sceDmaChan *)D9_CHCR,              /* toSPR */
};
int sceDmaDebugMode = 0;

static char __ps2_libinfo__[16] = "PsIIlibdma  2300"; /* unused, but part of the layout */

/* Reset skips the three SIF channel blocks. */
static int isclr[DMA_NCHAN] = { 1, 1, 1, 1, 1, 0, 0, 0, 1, 1 };

/* Channel IDs index the D_CTRL encodings. Unsupported channels select zero (disabled). */
static u_char ststbl[DMA_NCHAN] = { 0, 0, 0, 3, 0, 1, 0, 0, 2, 0 };
static u_char stdtbl[DMA_NCHAN] = { 0, 1, 2, 0, 0, 0, 3, 0, 0, 0 };
static u_char mfdtbl[DMA_NCHAN] = { 0, 2, 3, 0, 0, 0, 0, 0, 0, 0 };

sceDmaEnv sceDmaCurrentEnv = { 0 };     /* last accepted request */

#define DMA_CHCR(d) (*(volatile u_int *)&(d)->chcr)
#define DMA_BUSY(d) (DMA_CHCR(d) & D_CHCR_STR_M)
#define DMA_MADR(d) (*(volatile u_int *)&(d)->madr)

/* On timeout, tries to stop the channel and checks the condition again. */
#define DMA_WAIT_WHILE(d, timeout, condition) \
    while (condition) { \
        if (--(timeout) < 0) { \
            printf("libdma: sync timeout\n"); \
            while ((d)->chcr.STR) { \
                (d)->chcr.STR = 0; \
            } \
        } \
    }

#define DMA_WAIT(d, timeout) DMA_WAIT_WHILE(d, timeout, DMA_BUSY(d))

/* A current address of -1 suppresses the write regardless of the new address. */
#define DMA_SET_ADDR(reg, addr) \
    { \
        if ((reg) != (void *)DMA_KEEP_ADDR) { \
            (reg) = (addr); \
        } \
    }

/* Normal and interleave counts are in quadwords. Chain tags supply their own counts. */
#define DMA_START(d, count, mode, dir) \
    { \
        (d)->qwc = (count); \
        (d)->chcr.MOD = (mode); \
        (d)->chcr.DIR = (dir); \
        (d)->chcr.STR = 1; \
    }

static void memclr(void *addr, int size)
{
	char *c = addr;

	while (size--) {
		*c++ = 0;
	}
}

sceDmaChan *sceDmaGetChan(int id)
{
	if ((u_int)id < DMA_NCHAN) {
		return dch[id];
	}
	return 0;
}

/* Returns the previous DMA enable bit and leaves it unchanged unless DMA_RESET_ENABLE is requested. */
int sceDmaReset(int mode)
{
	int i;
	int ret;
	sceDmaEnv env;

	ret = *D_CTRL & D_CTRL_DMAE_M;
	for (i = 0; i < DMA_NCHAN; i++) {
		if (isclr[i]) {
			sceDmaChan *d = dch[i];

			*(u_int *)&d->chcr = 0;
			d->tadr = 0;
			d->madr = 0;
			d->as1 = 0;
			d->as0 = 0;
			d->sadr = 0;
		}
	}
	/* Writing ones clears pending flags and toggles interrupt masks. */
	*D_STAT = DMA_RESET_STATUS;
	*D_STAT &= DMA_RESET_MASK;
	memclr(&env, sizeof(env));
	sceDmaPutEnv(&env);
	if (mode == DMA_RESET_ENABLE) {
		*D_CTRL |= D_CTRL_DMAE_M;
	}
	return ret;
}

int sceDmaDebug(int mode)
{
	int old = sceDmaDebugMode;

	sceDmaDebugMode = mode;
	return old;
}

/* Returns the negated field number (starting at 1) on an invalid selection. */
int sceDmaPutEnv(sceDmaEnv *env)
{
	u_int ctrl = *D_CTRL;
	u_int pcr = *D_PCR;        /* redundant as written */
	u_int sqwc = *D_SQWC;      /* redundant as written */
	u_int rbor = *D_RBOR;      /* redundant as written */
	u_int rbsr = *D_RBSR;      /* redundant as written */

	if (env->sts >= DMA_NCHAN) {
		return -1;
	}
	if (env->std >= DMA_NCHAN) {
		return -2;
	}
	if (env->mfd >= DMA_NCHAN) {
		return -3;
	}
	if (env->rcycle > DMA_MAX_RCYCLE) {
		return -4;
	}
	ctrl = (ctrl & ~D_CTRL_STS_M) | (ststbl[env->sts] << D_CTRL_STS_O);
	ctrl = (ctrl & ~D_CTRL_STD_M) | (stdtbl[env->std] << D_CTRL_STD_O);
	ctrl = (ctrl & ~D_CTRL_MFD_M) | (mfdtbl[env->mfd] << D_CTRL_MFD_O);
	if (env->rcycle) {
		ctrl |= D_CTRL_RELE_M;
		ctrl = (ctrl & ~DMA_RCYC_LOW_MASK) | ((env->rcycle - 1) << D_CTRL_RCYC_O);
	} else {
		ctrl &= ~D_CTRL_RELE_M;
	}
	pcr = ((u_int)env->express << DMA_EXPRESS_SHIFT) | env->notify;
	sqwc = ((u_int)env->tqwc << DMA_TQWC_SHIFT) | env->sqwc;
	rbor = (u_int)env->rbadr;
	rbsr = env->rbmsk;
	*D_CTRL = ctrl;
	*D_PCR = pcr;
	*D_SQWC = sqwc;
	*D_RBOR = rbor;
	*D_RBSR = rbsr;
	sceDmaCurrentEnv = *env;
	return 0;
}

sceDmaEnv *sceDmaGetEnv(sceDmaEnv *env)
{
	*env = sceDmaCurrentEnv;
	return env;
}

/* Returns the old stall address and leaves it unchanged for -1. */
u_int sceDmaPutStallAddr(u_int addr)
{
	u_int old = *D_STADR;

	if (addr != DMA_KEEP_ADDR) {
		*D_STADR = addr;
	}
	return old;
}

void sceDmaSend(sceDmaChan *d, void *tag)
{
	int timeout = DMA_TIMEOUT;

	DMA_WAIT(d, timeout);
	DMA_SET_ADDR(d->tadr, tag);
	DMA_START(d, 0, DMA_CHAIN, DMA_FROM_MEM);
}

void sceDmaSendN(sceDmaChan *d, void *addr, int size)
{
	int timeout = DMA_TIMEOUT;

	DMA_WAIT(d, timeout);
	DMA_SET_ADDR(d->madr, addr);
	DMA_START(d, size, DMA_NORMAL, DMA_FROM_MEM);
}

void sceDmaSendI(sceDmaChan *d, void *addr, int size)
{
	int timeout = DMA_TIMEOUT;

	DMA_WAIT(d, timeout);
	DMA_SET_ADDR(d->madr, addr);
	DMA_START(d, size, DMA_INTERLEAVE, DMA_FROM_MEM);
}

void sceDmaRecv(sceDmaChan *d)
{
	int timeout = DMA_TIMEOUT;

	DMA_WAIT(d, timeout);
	DMA_START(d, 0, DMA_CHAIN, DMA_TO_MEM);
}

void sceDmaRecvN(sceDmaChan *d, void *addr, int size)
{
	int timeout = DMA_TIMEOUT;

	DMA_WAIT(d, timeout);
	DMA_SET_ADDR(d->madr, addr);
	DMA_START(d, size, DMA_NORMAL, DMA_TO_MEM);
}

void sceDmaRecvI(sceDmaChan *d, void *addr, int size)
{
	int timeout = DMA_TIMEOUT;

	DMA_WAIT(d, timeout);
	DMA_SET_ADDR(d->madr, addr);
	DMA_START(d, size, DMA_INTERLEAVE, DMA_TO_MEM);
}

/* Returns STR in poll mode. A zero timeout selects the default poll count when waiting. */
int sceDmaSync(sceDmaChan *d, int mode, int timeout)
{
	if (mode == DMA_POLL) {
		return d->chcr.STR;
	}
	if (timeout == 0) {
		timeout = DMA_TIMEOUT;
	}
	DMA_WAIT(d, timeout);
	return 0;
}

/* Returns whether the channel address is still below addr in poll mode. */
int sceDmaWatch(sceDmaChan *d, void *addr, int mode, int timeout)
{
	if (mode == DMA_POLL) {
		return DMA_MADR(d) < (u_int)addr;
	}
	if (timeout == 0) {
		timeout = DMA_TIMEOUT;
	}
	DMA_WAIT_WHILE(d, timeout, DMA_MADR(d) < (u_int)addr); /* NOTE: bug: can wait forever after stopping DMA */
	return 0;
}

/* Returns the control word for sceDmaRestart and releases any prior DMA hold. */
u_int sceDmaPause(sceDmaChan *d)
{
	u_int chcr;

	if (!*D_ENABLER) {
		*D_ENABLEW = DMA_PAUSE_BIT; /* NOTE: bug: misses CPND at bit 16, so DMA is not held */
	}
	chcr = DMA_CHCR(d);
	DMA_CHCR(d) = chcr & ~D_CHCR_STR_M;
	*D_ENABLEW = 0;
	return chcr;
}

/* Returns STR as it was before restoring the control word. */
u_int sceDmaRestart(sceDmaChan *d, u_int chcr)
{
	u_int str = d->chcr.STR;

	*(u_int *)&d->chcr = chcr;
	return str;
}
