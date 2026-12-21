/*
 * SIFMAN: the IOP's end of the SIF, the interface between the IOP and the EE:
 * the DMA channels SIF0 (to the EE), SIF1 (from the EE) and SIF2, the
 * registers the two processors exchange addresses and flags through, and the
 * queue of transfers to the EE.
 */

#include <kernel.h>
#include <iopregs.h>
#include <dmacman.h>
#include <sif.h>

static char __ps2_libinfo__[16] = "PsIIsifman  2340"; /* unused, but part of the layout */

ModuleInfo Module = { "IOP_SIF_manager", 0x0201 };

extern struct _iop_library _exp_sifman;

/* SBUS, the bus between the IOP and the EE, as the IOP sees it */
static volatile u_int *const SBUS_CTRL = IOP_SBUS_CTRL;
static volatile u_int *const SBUS_CTRL2 = (volatile u_int *)0xbf801454;     /* unused, but part of the layout */

/* the registers of the SIF */
static volatile u_int *const SIF_MSCOM = (volatile u_int *)0xbd000000;      /* the EE's command buffer */
static volatile u_int *const SIF_SMCOM = (volatile u_int *)0xbd000010;      /* the IOP's command buffer */
static volatile u_int *const SIF_MSFLG = (volatile u_int *)0xbd000020;      /* flags of the EE to the IOP */
static volatile u_int *const SIF_SMFLG = IOP_SIF_SMFLG;                     /* flags of the IOP to the EE */
static volatile u_int *const SIF_CTRL = (volatile u_int *)0xbd000040;
/* another pointer to the same register */
static volatile u_int *const SIF_CTRL_R = (volatile u_int *)0xbd000040;     /* unused, but part of the layout */
static volatile u_int *const SIF_REG60 = (volatile u_int *)0xbd000060;
static volatile u_int *const SIF_REG70 = (volatile u_int *)0xbd000070;      /* unused, but part of the layout */

/* the IOP's DMA channels of the SIF: 2 (SIF2), 9 (SIF0) and 10 (SIF1) */
static volatile u_int *const DMA2_MADR = (volatile u_int *)0xbf8010a0;
static volatile u_int *const DMA2_BCR = (volatile u_int *)0xbf8010a4;       /* unused, but part of the layout */
static volatile u_short *const DMA2_BS = (volatile u_short *)0xbf8010a4;    /* words a block */
static volatile u_short *const DMA2_BA = (volatile u_short *)0xbf8010a6;    /* blocks */
static volatile u_int *const DMA2_CHCR = (volatile u_int *)0xbf8010a8;
static volatile u_int *const DMA9_MADR = (volatile u_int *)0xbf801520;
static volatile u_int *const DMA9_BCR = (volatile u_int *)0xbf801524;       /* unused, but part of the layout */
static volatile u_short *const DMA9_BS = (volatile u_short *)0xbf801524;
static volatile u_short *const DMA9_BA = (volatile u_short *)0xbf801526;
static volatile u_int *const DMA9_CHCR = (volatile u_int *)0xbf801528;
static volatile u_int *const DMA9_TADR = (volatile u_int *)0xbf80152c;
static volatile u_int *const DMA9_REG60 = (volatile u_int *)0xbf801560;     /* unused, but part of the layout */
static volatile u_int *const DMA10_MADR = (volatile u_int *)0xbf801530;
static volatile u_int *const DMA10_BCR = (volatile u_int *)0xbf801534;      /* unused, but part of the layout */
static volatile u_short *const DMA10_BS = (volatile u_short *)0xbf801534;
static volatile u_short *const DMA10_BA = (volatile u_short *)0xbf801536;
static volatile u_int *const DMA10_CHCR = (volatile u_int *)0xbf801538;
static volatile u_int *const DMA10_REG64 = (volatile u_int *)0xbf801564;    /* unused, but part of the layout */
static volatile u_int *const DMA_DPCR = (volatile u_int *)0xbf8010f0;
static volatile u_int *const DMA_DICR = (volatile u_int *)0xbf8010f4;       /* unused, but part of the layout */
static volatile u_int *const DMA_DPCR2 = (volatile u_int *)0xbf801570;
static volatile u_int *const DMA_DICR2 = (volatile u_int *)0xbf801574;      /* unused, but part of the layout */
static volatile u_int *const DMA_DMACEN = (volatile u_int *)0xbf801578;     /* unused, but part of the layout */
static volatile u_int *const DMA_DMACINTEN = (volatile u_int *)0xbf80157c;  /* unused, but part of the layout */
static volatile u_int *const POST2 = (volatile u_int *)IOP_POST2_ADDR;      /* unused, but part of the layout */

#define SIF_REG60_PHYS      0x1d000060
#define SIF_REG60_HIGH_MASK 0xfffff000

/* SBUS_CTRL */
#define SBUS_CTRL_SIF       0x01
#define SBUS_CTRL_10        0x10    /* cleared by writing it */

/* SIF_CTRL: the channel the IOP is about to use */
#define SIF_CTRL_SIF0       0x20
#define SIF_CTRL_SIF1       0x40
#define SIF_CTRL_SIF2       0x80

/* DPCR, DPCR2: the enables of the channels */
#define DPCR_DMA2_EN        0x00000800
#define DPCR2_DMA9_EN       0x00000800
#define DPCR2_DMA10_EN      0x00008000

/* CHCR */
#define CHCR_TAG            0x00000100
#define CHCR_CHAIN          0x00000400
#define CHCR_BSN            0x40000000

#define SIF0_SEND_CHAIN     (DMAC_CHCR_TR | CHCR_CHAIN | DMAC_CHCR_BLOCK | CHCR_TAG | DMAC_FROM_MEM)

/* a block of a channel of the SIF */
#define DMA_BLOCK_WORDS     32

/* a tag of the chain SIF0 sends: the IOP's half, then the DMA tag of the EE */
struct sif_tag {
	u_int data;         /* the IOP's address | IOP_TAG_* */
	u_int words;        /* the size, in words */
	u_int count;        /* the size, in quadwords | EE_TAG_* */
	u_int addr;         /* the EE's address */
};

#define DMA_ADDR_MASK       0x00ffffff
#define IOP_TAG_WORD_MASK   0x00ffffff
#define EE_ADDR_MASK        0x1fffffff
#define EE_ADDR_MASK_SHORT  0x0fffffff
#define DMA_WORDS(size)     ((size) % 4 ? (size) / 4 + 1 : (size) / 4)
#define EE_TAG_QWC(words)   ((words) % 4 ? (words) / 4 + 1 : (words) / 4)

#define IOP_TAG_IRQ         0x40000000
#define IOP_TAG_END         0x80000000      /* the last tag of the chain */
#define EE_TAG_CNT          0x10000000
#define EE_TAG_IRQ          0x80000000

#define SIF_MAX_TAGS        32

/* the functions to call once a chain has been sent */
struct sif_callbacks {
	struct {
		sceSifDmaCallback func;
		void *data;
	} entry[SIF_MAX_TAGS];
	int count;
};

/*
 * The queue of SIF0: tags are added to the current buffer while the other one
 * is sent, and each buffer has its list of functions to call when it has been.
 */
struct sif_dma {
	u_short id;                         /* counts the chains sent */
	int index;                          /* the tags in the current buffer */
	struct sif_tag *curbuf;
	struct sif_tag buf[2][SIF_MAX_TAGS];
	struct sif_callbacks *exec;         /* of the chain being sent */
	struct sif_callbacks *fill;         /* of the current buffer */
	struct sif_callbacks cb[2];
	sceSifDmaCallback handler;            /* called at the end of each chain */
	void *handler_data;
};

static int sif_dma2_inited = 0;
static int sif_inited = 0;
static struct sif_dma sif;
static struct sif_tag one;

static void sif_dma_init(void);

int start(int argc, char *argv[])
{
	int prid;

	__asm__ volatile("mfc0 %0, $15" : "=r"(prid));   /* PRId */
	if (prid < PRID_IOP2) {
		return NO_RESIDENT_END;
	}
	if (*SBUS_CTRL & SBUS_CTRL_PS1_MODE) {
		return NO_RESIDENT_END;
	}
	if (*SIF_REG60 != SIF_REG60_PHYS && (*SIF_REG60 & SIF_REG60_HIGH_MASK) != 0) {
		return NO_RESIDENT_END;
	}
	return RegisterLibraryEntries(&_exp_sifman) != 0 ? NO_RESIDENT_END : RESIDENT_END;
}

/* The flags are read until two reads agree. */
#define READ_FLAG(reg, flag) \
    { \
        u_int next; \
        (flag) = *(reg); \
        while (1) { \
            next = *(reg); \
            if ((flag) == next) { \
                break; \
            } \
            (flag) = next; \
        } \
    }

static u_int get_msflag(void)
{
	u_int flag;

	READ_FLAG(SIF_MSFLG, flag);
	return flag;
}

static u_int get_smflag(void)
{
	u_int flag;

	READ_FLAG(SIF_SMFLG, flag);
	return flag;
}

void sceSifDma2Init(void)
{
	volatile u_int dummy;

	if (!sif_dma2_inited) {
		*DMA2_CHCR = 0;
		*DMA_DPCR |= DPCR_DMA2_EN;
		dummy = *DMA_DPCR;
		sif_dma2_inited = 1;
	}
}

void sceSifInit(void)
{
	volatile u_int dummy;
	int oldstat;
	int state;
	u_int flag;

	if (sif_inited) {
		return;
	}
	*DMA_DPCR2 |= DPCR2_DMA9_EN | DPCR2_DMA10_EN;
	*DMA9_CHCR = 0;
	*DMA10_CHCR = 0;
	sceSifDma2Init();
	if (*SBUS_CTRL & SBUS_CTRL_10) {
		*SBUS_CTRL |= SBUS_CTRL_10;
	}
	*SBUS_CTRL |= SBUS_CTRL_SIF;
	sif_dma_init();
	/* waits for the EE */
	CpuSuspendIntr(&oldstat);
	CpuEnableIntr();
	do {
		CpuSuspendIntr(&state);
		flag = get_msflag();
		CpuResumeIntr(state);
	} while (!(flag & SIF_STAT_SIFINIT));
	CpuResumeIntr(oldstat);
	sceSifSetDChain();
	sceSifSetSubAddr(0);
	*SIF_SMFLG = SIF_STAT_SIFINIT;
	dummy = *SIF_SMFLG;
	sif_inited = 1;
}

void shutdown(void)
{
	int oldstat;

	DisableIntr(INUM_DMA_9, &oldstat);
	ReleaseIntrHandler(INUM_DMA_9);
	*DMA9_CHCR = 0;
	*DMA10_CHCR = 0;
	if (*SBUS_CTRL & SBUS_CTRL_10) {
		*SBUS_CTRL |= SBUS_CTRL_10;
	}
}

int sceSifCheckInit(void)
{
	return sif_inited;
}

#define SELECT_CHANNEL(channel) \
    { \
        if (!(*SIF_CTRL & (channel))) { \
            *SIF_CTRL = (channel); \
        } \
    }

/* Starts SIF1 in the mode where the EE's tags say where its data goes. */
void sceSifSetDChain(void)
{
	SELECT_CHANNEL(SIF_CTRL_SIF1);
	*DMA10_CHCR = 0;
	*DMA10_BS = DMA_BLOCK_WORDS;
	*DMA10_CHCR = CHCR_BSN | DMAC_CHCR_TR | DMAC_CHCR_BLOCK | CHCR_TAG;
}

void sceSifSetDmaIntrHandler(sceSifDmaCallback handler, void *data)
{
	sif.handler = handler;
	sif.handler_data = data;
}

void sceSifResetDmaIntrHandler(void)
{
	sif.handler = NULL;
	sif.handler_data = NULL;
}

/* Runs the callbacks of the completed chain and starts the next chain if one is queued. */
static int sif_dma_intr(void *arg)
{
	struct sif_dma *s = arg;
	volatile u_int dummy;
	int i;

	if (s->handler != NULL) {
		s->handler(s->handler_data);
	}
	for (i = 0; i < s->exec->count; i++) {
		s->exec->entry[i].func(s->exec->entry[i].data);
	}
	s->exec->count = 0;
	if (!(*DMA9_CHCR & DMAC_CHCR_TR) && s->index > 0) {
		*DMA9_CHCR = 0;
		*DMA9_TADR = (u_int)s->curbuf;
		*DMA9_BS = DMA_BLOCK_WORDS;
		SELECT_CHANNEL(SIF_CTRL_SIF0);
		s->id++;
		s->index = 0;
		if (s->curbuf == s->buf[0]) {
			s->curbuf = s->buf[1];
			s->fill = &s->cb[1];
			s->exec = &s->cb[0];
		} else {
			s->fill = &s->cb[0];
			s->curbuf = s->buf[0];
			s->exec = &s->cb[1];
		}
		*DMA9_CHCR = SIF0_SEND_CHAIN;
		dummy = *DMA9_CHCR;
	}
	return 1;
}

static void sif_dma_init(void)
{
	int oldstat;

	sif.index = 0;
	sif.curbuf = sif.buf[0];
	sif.fill = &sif.cb[0];
	sif.cb[0].count = 0;
	sif.cb[1].count = 0;
	sif.exec = &sif.cb[1];
	sif.handler = NULL;
	sif.handler_data = NULL;
	CpuSuspendIntr(&oldstat);
	RegisterIntrHandler(INUM_DMA_9, HTYPE_C, sif_dma_intr, &sif);
	EnableIntr(INUM_DMA_9);
	CpuResumeIntr(oldstat);
}

static void sif_set_tag(sceSifDmaData *sdd)
{
	struct sif_tag *t = &sif.curbuf[sif.index];
	u_int words;
	u_int data;

	data = sdd->data & DMA_ADDR_MASK;
	words = (sdd->size + 3) >> 2;
	t->data = data;
	if (sdd->mode & SIF_DMA_INT_I) {
		t->data = data | IOP_TAG_IRQ;
	}
	t->words = words & IOP_TAG_WORD_MASK;
	t->count = EE_TAG_QWC(words) | EE_TAG_CNT;
	if (sdd->mode & SIF_DMA_INT_O) {
		t->count |= EE_TAG_IRQ;
	}
	t->addr = sdd->addr & EE_ADDR_MASK;
	sif.index++;
}

/*
 * Queues len transfers to the EE and returns their id: the count of chains
 * sent in bits 16-31, the first tag in the buffer in bits 8-15 and the number
 * of tags in bits 0-7; 0 when the buffer has no room for them.
 */
static u_int sif_set_dma(sceSifDmaData *sdd, int len, sceSifDmaCallback func, void *data)
{
	volatile u_int dummy;
	int index;
	u_short id;
	int i;

	if (SIF_MAX_TAGS - sif.index < len) {
		return 0;
	}
	index = sif.index;
	id = sif.id;
	if (index != 0) {
		sif.curbuf[sif.index - 1].data &= ~IOP_TAG_END;
	}
	for (i = 0; i < len; i++, sdd++) {
		sif_set_tag(sdd);
	}
	sif.curbuf[sif.index - 1].data |= IOP_TAG_END; /* NOTE: bug: index -1 if empty and len <= 0 */
	if (func != NULL) {
		sif.fill->entry[sif.fill->count].func =
		    func; /* NOTE: bug: len <= 0 can exhaust callbacks without tags */
		sif.fill->entry[sif.fill->count].data = data;
		sif.fill->count++;
	}
	if (!(*DMA9_CHCR & DMAC_CHCR_TR)) {
		*DMA9_CHCR = 0;
		*DMA9_TADR = (u_int)sif.curbuf;
		SELECT_CHANNEL(SIF_CTRL_SIF0);
		*DMA9_BS = DMA_BLOCK_WORDS;
		sif.id++;
		sif.index = 0;
		if (sif.curbuf == sif.buf[0]) {
			sif.curbuf = sif.buf[1];
			sif.fill = &sif.cb[1];
			sif.exec = &sif.cb[0];
		} else {
			sif.curbuf = sif.buf[0];
			sif.fill = &sif.cb[0];
			sif.exec = &sif.cb[1];
		}
		*DMA9_CHCR = SIF0_SEND_CHAIN;
		dummy = *DMA9_CHCR;
	}
	return (id << 16) | ((index & 0xff) << 8) | (len & 0xff);
}

u_int sceSifSetDma(sceSifDmaData *sdd, int len)
{
	return sif_set_dma(sdd, len, NULL, NULL);
}

u_int sceSifSetDmaIntr(sceSifDmaData *sdd, int len, sceSifDmaCallback func, void *data)
{
	return sif_set_dma(sdd, len, func, data);
}

/*
 * Returns 1 while the transfer of id waits in the queue, 0 while its chain is
 * being sent, -1 otherwise or whenever DMA9 is idle.
 */
int sceSifDmaStat(u_int id)
{
	u_short n;

	if (!(*DMA9_CHCR & DMAC_CHCR_TR)) {
		return -1; /* NOTE: bug: a queued chain can still be waiting for the interrupt */
	}
	n = id >> 16;
	if (sif.id == n) {
		return 1;
	}
	if (sif.id == n + 1) {     /* NOTE: bug: sif.id wraps to zero while n + 1 reaches 0x10000 */
		return 0;
	}
	return -1;
}

/* Sends one transfer at once, without the queue. */
void sceSifSetOneDma(u_int data, u_int addr, u_int size, u_int mode)
{
	struct sif_tag *t = &one;
	volatile u_int dummy;
	u_int words;

	data = (data & DMA_ADDR_MASK) | IOP_TAG_END;
	words = DMA_WORDS(size);
	t->data = data;
	t->words = words & IOP_TAG_WORD_MASK;
	if (mode & SIF_DMA_INT_I) {
		t->data = data | IOP_TAG_IRQ;
	}
	t->count = EE_TAG_QWC(words) | EE_TAG_CNT;
	if (mode & SIF_DMA_INT_O) {
		t->count |= EE_TAG_IRQ;
	}
	t->addr = addr & EE_ADDR_MASK_SHORT;
	SELECT_CHANNEL(SIF_CTRL_SIF0);
	*DMA9_CHCR = 0;
	*DMA9_TADR = (u_int)t;
	*DMA9_BS = DMA_BLOCK_WORDS;
	*DMA9_CHCR = SIF0_SEND_CHAIN;
	dummy = *DMA9_CHCR;
}

void sceSifSendSync(void)
{
	while (*DMA9_CHCR & DMAC_CHCR_TR) {
	}
}

int sceSifIsSending(void)
{
	return *DMA9_CHCR & DMAC_CHCR_TR;
}

#define SET_BLOCK_COUNT(reg, words) \
    { \
        if ((words) & (DMA_BLOCK_WORDS - 1)) { \
            *(reg) = (words) / DMA_BLOCK_WORDS + 1; \
        } else { \
            *(reg) = (words) / DMA_BLOCK_WORDS; \
        } \
    }

void sceSifDma0Transfer(void *addr, u_int size, int mode)
{
	volatile u_int dummy;
	u_int words;

	words = DMA_WORDS(size);
	SELECT_CHANNEL(SIF_CTRL_SIF0);
	*DMA9_CHCR = 0;
	*DMA9_MADR = (u_int)addr & DMA_ADDR_MASK;
	*DMA9_BS = DMA_BLOCK_WORDS;
	SET_BLOCK_COUNT(DMA9_BA, words);
	*DMA9_CHCR = DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM;
	dummy = *DMA9_CHCR;
}

void sceSifDma0Sync(void)
{
	while (*DMA9_CHCR & DMAC_CHCR_TR) {
	}
}

int sceSifDma0Sending(void)
{
	return *DMA9_CHCR & DMAC_CHCR_TR;
}

void sceSifDma1Transfer(void *addr, u_int size, int mode)
{
	volatile u_int dummy;
	u_int words;

	words = DMA_WORDS(size);
	SELECT_CHANNEL(SIF_CTRL_SIF1);
	*DMA10_CHCR = 0;
	*DMA10_MADR = (u_int)addr & DMA_ADDR_MASK;
	*DMA10_BS = DMA_BLOCK_WORDS;
	SET_BLOCK_COUNT(DMA10_BA, words);
	if (mode & SIF_DMA_BSN) {
		*DMA10_CHCR = CHCR_BSN | DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	} else {
		*DMA10_CHCR = DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	}
	dummy = *DMA10_CHCR;
}

void sceSifDma1Sync(void)
{
	while (*DMA10_CHCR & DMAC_CHCR_TR) {
	}
}

int sceSifDma1Sending(void)
{
	return *DMA10_CHCR & DMAC_CHCR_TR;
}

void sceSifDma2Transfer(void *addr, u_int size, int mode)
{
	volatile u_int dummy;
	u_int words;

	words = DMA_WORDS(size);
	SELECT_CHANNEL(SIF_CTRL_SIF2);
	*DMA2_CHCR = 0;
	*DMA2_MADR = (u_int)addr & DMA_ADDR_MASK;
	*DMA2_BS = words <= DMA_BLOCK_WORDS ? words : DMA_BLOCK_WORDS;
	SET_BLOCK_COUNT(DMA2_BA, words);
	if (mode & SIF_DMA_TO_EE) {
		*DMA2_CHCR = DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM;
	} else if (mode & SIF_DMA_BSN) {
		*DMA2_CHCR = CHCR_BSN | DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	} else {
		*DMA2_CHCR = DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	}
	dummy = *DMA2_CHCR;
}

void sceSifDma2Sync(void)
{
	while (*DMA2_CHCR & DMAC_CHCR_TR) {
	}
}

int sceSifDma2Sending(void)
{
	return *DMA2_CHCR & DMAC_CHCR_TR;
}

u_int sceSifGetMSFlag(void)
{
	return get_msflag();
}

u_int sceSifSetMSFlag(u_int val)
{
	*SIF_MSFLG = val;
	return get_msflag();
}

u_int sceSifGetSMFlag(void)
{
	return get_smflag();
}

u_int sceSifSetSMFlag(u_int val)
{
	*SIF_SMFLG = val;
	return get_smflag();
}

u_int sceSifGetMainAddr(void)
{
	return *SIF_MSCOM;
}

u_int sceSifGetSubAddr(void)
{
	return *SIF_SMCOM;
}

u_int sceSifSetSubAddr(u_int addr)
{
	*SIF_SMCOM = addr;
	return *SIF_SMCOM;
}

/* Raises the SBUS interrupt on the EE. */
void sceSifIntrMain(void)
{
	volatile u_int dummy;

	*SBUS_CTRL |= SBUS_CTRL_EE_INTR;
	*SBUS_CTRL &= ~SBUS_CTRL_EE_INTR;
	dummy = *SBUS_CTRL;
}
