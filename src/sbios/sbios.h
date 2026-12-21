/*
 * The SBIOS: the EE services the Linux kernel calls through sbios(func, arg).
 * Types and declarations shared by its parts.
 */
#ifndef SBIOS_H
#define SBIOS_H

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;

#define EE_CACHE_LINE 64
#define ROM_BASE 0xbfc00000
#define nop() __asm__ __volatile__ ("nop")

static __inline__ void *memset(void *s, int c, int n)
{
	u_char *p = s;

	while (n--) {
		*p++ = c;
	}
	return s;
}

static __inline__ void *memcpy(void *d, const void *s, int n)
{
	u_char *p = d;
	const u_char *q = s;

	while (n--) {
		*p++ = *q++;
	}
	return d;
}

/* Cached and uncached aliases of physical memory. */
#define PHYSADDR(a)	((u_int)(a) & 0x1fffffff)
#define UNCACHED(a)	((u_int)(a) | 0xa0000000)

#define KSEG0ADDR(a) (PHYSADDR(a) | 0x80000000)
#define KSEG1ADDR(a) UNCACHED(PHYSADDR(a))

/* Restoring Status preserves the current interrupt mask. */
#define __save_flags(x)						\
__asm__ __volatile__(						\
	".set\tnoreorder\n\t"					\
	"mfc0\t%0,$12\n\t"					\
	".set\treorder"						\
	: "=r" (x)						\
	: /* no inputs */					\
	: "memory")

extern __inline__ void __cli(void)
{
	__asm__ __volatile__(".set\tnoreorder\n\t"
	                     ".set\tnoat\n\t"
	                     "mfc0\t$1,$12\n\t"
	                     "ori\t$1,1\n\t"
	                     "xori\t$1,1\n\t"
	                     "mtc0\t$1,$12\n\t"
	                     "sync.p\n\t"
	                     ".set\tat\n\t"
	                     ".set\treorder"
	    : /* no outputs */
	    : /* no inputs */
	    : "$1", "memory");
}

extern __inline__ void __restore_flags(int flags)
{
	__asm__ __volatile__(".set\tnoreorder\n\t"
	                     "mfc0\t$8,$12\n\t"
	                     "li\t$9,0xff00\n\t"
	                     "and\t$8,$9\n\t"
	                     "nor\t$9,$0,$9\n\t"
	                     "and\t%0,$9\n\t"
	                     "or\t%0,$8\n\t"
	                     "mtc0\t%0,$12\n\t"
	                     "sync.p\n\t"
	                     ".set\treorder"
	    : /* no output */
	    : "r"(flags)
	    : "$8", "$9", "memory");
}

#define DI(flags)	{ __save_flags(flags); __cli(); }
#define EI(flags)	__restore_flags(flags)

/* An IOP tag occupies the first quadword of each SIF DMA buffer. */
#define SIF_DMA_QWORDS 8
#define SIF_DMA_PAYLOAD (SIF_DMA_QWORDS - 1)
#define QWORD_SHIFT 4
#define QWORD_SIZE (1 << QWORD_SHIFT)
#define QWORD_COUNT(bytes) (((bytes) + QWORD_SIZE - 1) >> QWORD_SHIFT)

typedef struct {
	u_int data;  /* source in EE memory */
	u_int addr;  /* destination in IOP memory */
	u_int size;  /* bytes */
	u_int mode;  /* SIF_DMA_* */
} sceSifDmaData;

#define SIF_DMA_INT_I	0x02	/* interrupt the EE when done */
#define SIF_DMA_INT_O	0x04	/* interrupt the IOP when done */
#define SIF_DMA_TAG	0x20	/* data reserves space for the IOP tag */
#define SIF_DMA_ERT	0x40 /* end the IOP transfer */

/* registers of sceSifSetReg / sceSifGetReg */
#define SIF_REG_MAINADDR	1
#define SIF_REG_SUBADDR		2
#define SIF_REG_MSFLAG		3
#define SIF_REG_SMFLAG		4
#define SIF_REG_ID_SYSTEM	0x80000000

int sceSifInit(void);
void sceSifExit(void);
void sceSifSetDChain(void);
void sceSifStopDma(void);
u_int sceSifSetDma(sceSifDmaData *sdd, int len);
int sceSifDmaStat(u_int id);
u_int sceSifSetReg(u_int reg, u_int val);
u_int sceSifGetReg(u_int reg);

/* write back and invalidate the whole data cache */
void WriteBackDCache(void);

#endif
