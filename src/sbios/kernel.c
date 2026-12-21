/*
 * The EE kernel's SIF services, done by the SBIOS itself: SIF DMA to the IOP
 * through a ring of DMA tags, and the SIF registers.
 */
#include "sbios.h"

#define D5_CHCR		((volatile u_int *)0xb000c000)	/* SIF0, IOP to EE */
#define D5_QWC		((volatile u_int *)0xb000c020)
#define D6_CHCR		((volatile u_int *)0xb000c400)	/* SIF1, EE to IOP */
#define D6_MADR		((volatile u_int *)0xb000c410)
#define D6_QWC		((volatile u_int *)0xb000c420)
#define D6_TADR		((volatile u_int *)0xb000c430)
#define D_ENABLER	((volatile u_int *)0xb000f520)
#define D_ENABLEW	((volatile u_int *)0xb000f590)

#define SIF_MSCOM	((volatile u_int *)0xb000f200)
#define SIF_SMCOM	((volatile u_int *)0xb000f210)
#define SIF_MSFLG	((volatile u_int *)0xb000f220)
#define SIF_SMFLG	((volatile u_int *)0xb000f230)
#define SIF_CTRL	((volatile u_int *)0xb000f240)
#define SIF_F260	((volatile u_int *)0xb000f260)

/* SIF, DMA controller and interrupt controller register addresses. */
/* clang-format off */
static const u_int sif_regs[] = { /* unused, but part of the layout */
	(u_int)D5_CHCR, 0xb000c010, (u_int)D5_QWC,			/* SIF0 */
	(u_int)D6_CHCR, (u_int)D6_MADR, (u_int)D6_QWC, (u_int)D6_TADR,	/* SIF1 */
	0xb000c800, 0xb000c810, 0xb000c820,			/* SIF2 */
	0xb000e000, 0xb000e010, 0xb000e020, 0xb000e030,	/* D_CTRL ... */
	0xb000e040, 0xb000e050, 0xb000e060,
	0xb000f000, 0xb000f010,				/* INTC */
	(u_int)SIF_MSCOM, (u_int)SIF_SMCOM, (u_int)SIF_MSFLG, (u_int)SIF_SMFLG,
	(u_int)SIF_CTRL, (u_int)SIF_CTRL, (u_int)SIF_F260, 0xb000f280,
	0xb000f290, 0xb000f2a0, 0xb000f2b0, 0xb000f2c0,
	(u_int)D_ENABLER, (u_int)D_ENABLEW,
};
/* clang-format on */

#define CHCR_CHAIN 0x004
#define CHCR_TIE 0x080
#define CHCR_STR	0x100
#define D_ENABLE_CPND	0x10000

/* DMA tag: qwc, id and irq in the first word, the address in the second */
#define TAG_CONTROL_SHIFT 16
#define TAG_PCE 0x0c000000
#define TAG_REFE	0x00000000
#define TAG_NEXT	0x20000000
#define TAG_REF		0x30000000
#define TAG_IRQ		0x80000000

/* the tag of an IOP transfer: destination and flags, then its size in words */
#define IOP_TAG_ADDR 0x00ffffff
#define IOP_TAG_INT	0x40000000
#define IOP_TAG_ERT	0x80000000

#define NTAGS		63	/* the 64th links the ring back to the first */
#define SIF_SYSREG_COUNT 32
#define SIF_WORK_COUNT 8
#define DMA_ID(round, start, count) (((round) << 16) | ((start) << 8) | (u_char)(count))
#define DMA_ROUND(id) ((id) >> 16)
#define DMA_START(id) (((id) >> 8) & 0xff)
#define DMA_COUNT(id) ((id) & 0xff)

struct sif_dmatag {
	u_int tag;
	u_int addr;
	u_int pad[2]; /* unused, but part of the layout */
};

struct sif_qword {
	u_int w[4];
};

struct sif_dmabuf {
	u_int addr;
	u_int size;
	u_int pad[2]; /* unused, but part of the layout */
	struct sif_qword data[SIF_DMA_PAYLOAD];
};

static int sif_inited = 0;

static u_int sif_work[SIF_WORK_COUNT][4];
static u_int sif_sreg[SIF_SYSREG_COUNT];
static u_char sif_dmaindex;
static u_short sif_dmaid; /* increments on each trip around the ring */
static struct sif_dmatag sif_dmatag[NTAGS + 1] __attribute__((aligned(EE_CACHE_LINE)));
static struct sif_dmabuf sif_dmabuf[NTAGS] __attribute__((aligned(EE_CACHE_LINE)));

static int sif_dma_init(void);
static void sif_dma_exit(void);

#define SIF_FLAG_DELAY() { \
    nop(); nop(); nop(); nop(); nop(); \
    nop(); nop(); nop(); nop(); nop(); \
    nop(); nop(); nop(); nop(); nop(); \
    nop(); nop(); nop(); nop(); nop(); \
}

/* Wait for two reads of a flag register to agree. */
static u_int sif_read_msflg(void)
{
	u_int v, w;

	v = *SIF_MSFLG;
	while (1) {
		SIF_FLAG_DELAY();
		w = *SIF_MSFLG;
		if (v == w)
			break;
		v = w;
	}
	return v;
}

static u_int sif_read_smflg(void)
{
	u_int v, w;

	v = *SIF_SMFLG;
	while (1) {
		SIF_FLAG_DELAY();
		w = *SIF_SMFLG;
		if (v == w)
			break;
		v = w;
	}
	return v;
}

int sceSifInit(void)
{
	int i;
	u_int *p;

	if (sif_inited)
		return 0;
	sif_inited = 1;

	for (i = 0; i < SIF_WORK_COUNT; i++) {
		p = (u_int *)UNCACHED(sif_work[i]);
		p[0] = 0;
		p[1] = 0;
		p[2] = 0;
		p[3] = 0;
	}
	for (i = 0; i < SIF_SYSREG_COUNT; i++)
		*(u_int *)UNCACHED(sif_work[i]) = 0; /* Writes past sif_work into the following SIF state. */
	for (i = 0; i < SIF_SYSREG_COUNT; i++)
		sif_sreg[i] = 0;

	*SIF_F260 = 0xff;
	*D5_CHCR = 0;
	*D6_CHCR = 0;
	sceSifSetDChain();
	if (sif_dma_init() < 0)
		return -1;
	return 0;
}

void sceSifExit(void)
{
	sif_inited = 0;
	sif_dma_exit();
}

void sceSifSetDChain(void)
{
	u_int sr;
	volatile u_int dummy;

	DI(sr);
	*D5_CHCR = 0;
	*D5_QWC = 0;
	*D5_CHCR = CHCR_CHAIN | CHCR_TIE | CHCR_STR;
	dummy = *D5_CHCR;
	EI(sr);
}

void sceSifStopDma(void)
{
	volatile u_int dummy;

	*D5_CHCR = 0;
	*D5_QWC = 0;
	dummy = *D5_QWC;
}

static int sif_dma_init(void)
{
	struct sif_dmatag *tag;

	sif_dmaid = 0xffff;
	sif_dmaindex = NTAGS - 1;
	tag = (struct sif_dmatag *)KSEG1ADDR(&sif_dmatag[NTAGS]);
	tag->tag = TAG_NEXT;
	tag->addr = PHYSADDR(&sif_dmatag[0]);
	*D6_QWC = 0;
	*D6_TADR = PHYSADDR(&sif_dmatag[0]);
	return 0;
}

static void sif_dma_exit(void)
{}

/* Sends buffers with room for an IOP tag in place. Otherwise copies the first quadwords
 * behind an IOP tag and references any remaining data with a second EE tag. */
static void sif_set_dma(u_int data, u_int addr, u_int size, int mode, int control)
{
	struct sif_dmatag *tag;
	struct sif_dmabuf *buf;
	u_int qwc;
	int n, i;
	struct sif_qword *d;
	u_int flags, int_o, ert;

	if (++sif_dmaindex == NTAGS) {
		sif_dmaindex = 0;
		sif_dmaid++;
	}
	qwc = QWORD_COUNT(size);
	tag = (struct sif_dmatag *)KSEG1ADDR(&sif_dmatag[sif_dmaindex]);
	if (mode & SIF_DMA_TAG) {
		tag->tag = (control << TAG_CONTROL_SHIFT) | qwc;
		if (mode & SIF_DMA_INT_I)
			tag->tag |= TAG_IRQ;
		tag->addr = PHYSADDR(data);
		buf = (struct sif_dmabuf *)KSEG1ADDR(data);
		qwc--;
		int_o = mode & SIF_DMA_INT_O;
		ert = mode & SIF_DMA_ERT;
	} else {
		if (qwc > SIF_DMA_PAYLOAD) {
			tag->tag = TAG_REF | SIF_DMA_QWORDS;
			tag->addr = PHYSADDR(&sif_dmabuf[sif_dmaindex]);
			buf = (struct sif_dmabuf *)KSEG1ADDR(&sif_dmabuf[sif_dmaindex]);
			n = SIF_DMA_PAYLOAD;
			if (++sif_dmaindex == NTAGS) {
				sif_dmaindex = 0;
				sif_dmaid++;
			}
			tag = (struct sif_dmatag *)KSEG1ADDR(&sif_dmatag[sif_dmaindex]);
			tag->tag = (control << TAG_CONTROL_SHIFT) | (qwc - SIF_DMA_PAYLOAD);
			if (mode & SIF_DMA_INT_I)
				tag->tag |= TAG_IRQ;
			tag->addr = PHYSADDR(data + SIF_DMA_PAYLOAD * QWORD_SIZE);
		} else {
			tag->tag = (control << TAG_CONTROL_SHIFT) | (qwc + 1);
			if (mode & SIF_DMA_INT_I)
				tag->tag |= TAG_IRQ;
			tag->addr = PHYSADDR(&sif_dmabuf[sif_dmaindex]);
			buf = (struct sif_dmabuf *)KSEG1ADDR(&sif_dmabuf[sif_dmaindex]);
			n = qwc;
		}
		int_o = mode & SIF_DMA_INT_O;
		ert = mode & SIF_DMA_ERT;
		d = buf->data;
		for (i = 0; i < n; i++)
			d[i] = ((struct sif_qword *)KSEG1ADDR(data))[i];
	}
	flags = int_o ? IOP_TAG_INT : 0;
	if (ert)
		flags |= IOP_TAG_ERT;
	buf->addr = (addr & IOP_TAG_ADDR) | flags;
	buf->size = qwc << 2;
}

/* TADR points one tag past the current transfer. */
#define SIF_CURRENT_TAG() (((*D6_TADR - PHYSADDR(sif_dmatag)) >> QWORD_SHIFT) - 1)

/* the number of tags free in the ring */
static int sif_dma_free(void)
{
	int cur, n;

	cur = SIF_CURRENT_TAG();
	if (cur < 0)
		cur = NTAGS - 1;
	if (cur == sif_dmaindex)
		n = (*D6_QWC == 0) ? NTAGS : NTAGS - 1;
	else if (cur < sif_dmaindex)
		n = (NTAGS - 1) - sif_dmaindex + cur;
	else
		n = cur - sif_dmaindex - 1;
	return n;
}

/* Converts the previous end tag to REF so DMA continues into the new batch. */
static void sif_dma_link(int free)
{
	struct sif_dmatag *tag;

	if (free == NTAGS)
		return;
	tag = (struct sif_dmatag *)KSEG1ADDR(&sif_dmatag[sif_dmaindex]);
	if (free == NTAGS - 1) {
		/* Resume a partially transferred tag at the current DMA address. */
		tag->tag &= TAG_IRQ | TAG_PCE;
		tag->tag |= TAG_REF | *D6_QWC;
		tag->addr = *D6_MADR;
		*D6_QWC = 0;
		*D6_TADR = PHYSADDR(tag);
	} else
		tag->tag |= TAG_REF;
}

u_int sceSifSetDma(sceSifDmaData *sdd, int len)
{
	u_int sr;
	volatile u_int dummy;
	sceSifDmaData *p;
	int free, need, i;
	u_char index;
	u_short id;
	u_int ret;

	DI(sr);
	*D_ENABLEW = *D_ENABLER | D_ENABLE_CPND;
	dummy = *D6_CHCR;
	dummy = *D6_CHCR;
	*D6_CHCR = 0;
	dummy = *D6_CHCR;
	*D_ENABLEW = *D_ENABLER & ~D_ENABLE_CPND;

	free = sif_dma_free();
	need = 0;
	for (i = 0, p = sdd; i < len; i++, p++) {
		if (p->mode & SIF_DMA_TAG)
			need++;
		else if (p->size <= SIF_DMA_PAYLOAD * QWORD_SIZE)
			need++;
		else
			need += 2;
	}
	if (free < need)
		ret = 0;
	else {
		index = (sif_dmaindex + 1) % NTAGS;
		if (index == 0)
			id = sif_dmaid + 1;
		else
			id = sif_dmaid;
		sif_dma_link(free);
		for (i = 0; i < len - 1; i++, sdd++)
			sif_set_dma(sdd->data, sdd->addr, sdd->size, sdd->mode, TAG_REF >> TAG_CONTROL_SHIFT);
		sif_set_dma(sdd->data, sdd->addr, sdd->size, sdd->mode, TAG_REFE >> TAG_CONTROL_SHIFT);
		ret = DMA_ID(id, index, need);
	}
	*D6_CHCR |= CHCR_CHAIN | CHCR_TIE | CHCR_STR;
	dummy = *D6_CHCR;
	EI(sr);
	return ret;
}

/* Returns 1 for queued, 0 for in progress and -1 for inactive. */
int sceSifDmaStat(u_int id)
{
	u_int sr;
	int start, count, end, cur;
	u_short start_id, end_id, cur_id;

	DI(sr);
	if (!(*D6_CHCR & CHCR_STR)) {
		EI(sr);
		return -1;
	}
	start = DMA_START(id);
	count = DMA_COUNT(id);
	end = (start + count - 1) % NTAGS;
	start_id = DMA_ROUND(id);
	if (end < start)
		end_id = start_id + 1;
	else
		end_id = start_id;

	cur = SIF_CURRENT_TAG();
	if (cur < 0)
		cur = NTAGS - 1;
	if (sif_dmaindex < (u_char)cur)
		cur_id = sif_dmaid - 1;
	else
		cur_id = sif_dmaid;

	if ((cur_id == start_id && cur_id == end_id && cur >= start && end >= cur)
	    || (cur_id == start_id && cur_id == end_id - 1 && cur >= start)
	    || (cur_id == start_id + 1 && cur_id == end_id && end >= cur)) {
		EI(sr);
		return 0;
	}
	if ((cur_id == start_id && (cur_id == end_id || cur_id == end_id - 1) && cur < start)
	    || (cur_id == start_id - 1 && cur_id == end_id - 1 && end < cur)) {
		EI(sr);
		return 1;
	}
	EI(sr);
	return -1;
}

u_int sceSifGetMSFlag(void)
{
	return sif_read_msflg();
}

u_int sceSifSetMSFlag(u_int val)
{
	*SIF_MSFLG = val;
	return sif_read_msflg();
}

u_int sceSifGetSMFlag(void)
{
	return sif_read_smflg();
}

u_int sceSifSetSMFlag(u_int val)
{
	*SIF_SMFLG = val;
	return sif_read_smflg();
}

u_int sceSifGetMainAddr(void)
{
	return *SIF_MSCOM;
}

u_int sceSifGetSubAddr(void)
{
	return *SIF_SMCOM;
}

u_int sceSifSetMainAddr(u_int val)
{
	*SIF_MSCOM = val;
	return *SIF_MSCOM;
}

u_int sceSifGetCtrl(void)
{
	return *SIF_CTRL;
}

u_int sceSifSetReg(u_int reg, u_int val)
{
	u_int ret = 0;
	u_int n;

	switch (reg) {
	case SIF_REG_MAINADDR:
		ret = sceSifSetMainAddr(val);
		break;
	case SIF_REG_MSFLAG:
		ret = sceSifSetMSFlag(val);
		break;
	case SIF_REG_SMFLAG:
		ret = sceSifSetSMFlag(val);
		break;
	default:
		if ((reg & SIF_REG_ID_SYSTEM) && (n = reg & ~SIF_REG_ID_SYSTEM) < SIF_SYSREG_COUNT)
			sif_sreg[n] = val;
		else
			ret = 0; /* redundant as written */
		break;
	}
	return ret;
}

u_int sceSifGetReg(u_int reg)
{
	u_int ret;
	u_int n;

	switch (reg) {
	case SIF_REG_MAINADDR:
		ret = sceSifGetMainAddr();
		break;
	case SIF_REG_SUBADDR:
		ret = sceSifGetSubAddr();
		break;
	case SIF_REG_MSFLAG:
		ret = sceSifGetMSFlag();
		break;
	case SIF_REG_SMFLAG:
		ret = sceSifGetSMFlag();
		break;
	default:
		if ((reg & SIF_REG_ID_SYSTEM) && (n = reg & ~SIF_REG_ID_SYSTEM) < SIF_SYSREG_COUNT)
			ret = sif_sreg[n];
		else
			ret = 0;
		break;
	}
	return ret;
}
