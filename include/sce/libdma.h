/* libdma: EE DMA controller channels. */

#ifndef SCE_LIBDMA_H
#define SCE_LIBDMA_H

#include <eeregs.h>

#define SCE_DMA_VIF0    0
#define SCE_DMA_VIF1    1
#define SCE_DMA_GIF     2
#define SCE_DMA_fromIPU 3
#define SCE_DMA_toIPU   4
#define SCE_DMA_SIF0    5
#define SCE_DMA_SIF1    6
#define SCE_DMA_SIF2    7
#define SCE_DMA_fromSPR 8
#define SCE_DMA_toSPR   9

typedef struct _sceDmaTag {
	u_short qwc;
	u_char mark;
	u_char id;
	struct _sceDmaTag *next;
	u_int p[2];
} sceDmaTag __attribute__((aligned(16)));

typedef struct {
	tD_CHCR chcr;
	u_int p0[3];
	volatile void *madr;
	u_int p1[3];
	volatile u_int qwc;
	u_int p2[3];
	volatile sceDmaTag *tadr;
	u_int p3[3];
	volatile void *as0;
	u_int p4[3];
	volatile void *as1;
	u_int p5[3];
	u_int p6[4];
	u_int p7[4];
	volatile void *sadr;
	u_int p8[3];
} sceDmaChan;

typedef struct {
	u_char sts;
	u_char std;
	u_char mfd;
	u_char rcycle;
	u_short express;
	u_short notify;
	u_short sqwc;
	u_short tqwc;
	void *rbadr;
	u_int rbmsk;
} sceDmaEnv;

int sceDmaReset(int mode);
int sceDmaPutEnv(sceDmaEnv *env);
sceDmaEnv *sceDmaGetEnv(sceDmaEnv *env);
u_int sceDmaPutStallAddr(u_int addr);
sceDmaChan *sceDmaGetChan(int id);
int sceDmaDebug(int mode);
void sceDmaSend(sceDmaChan *d, void *tag);
void sceDmaSendN(sceDmaChan *d, void *addr, int size);
void sceDmaSendI(sceDmaChan *d, void *addr, int size);
void sceDmaRecv(sceDmaChan *d);
void sceDmaRecvN(sceDmaChan *d, void *addr, int size);
void sceDmaRecvI(sceDmaChan *d, void *addr, int size);
int sceDmaSync(sceDmaChan *d, int mode, int timeout);
int sceDmaWatch(sceDmaChan *d, void *addr, int mode, int timeout);
u_int sceDmaPause(sceDmaChan *d);
u_int sceDmaRestart(sceDmaChan *d, u_int chcr);

#endif /* SCE_LIBDMA_H */
