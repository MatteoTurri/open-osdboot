/* The interface of DMARELAY, as the Linux kernel calls it. */

#ifndef DMARELAY_H
#define DMARELAY_H

#include <sif.h>

#define SIFNUM_ATA_DMA_BEGIN        0x2000
#define SIFNUM_GetBufAddr           0
#define SIFNUM_DmaRead              1
#define SIFNUM_DmaWrite             2
#define SIFNUM_ATA_DMA_END          0x2001

/* 0x2002, 0x2003, 0x2004 and 0x2005 are obsolete */
#define SIFNUM_SMAP_TX_DMA_BEGIN    0x2006
#define SIFNUM_SmapGetTxBufAddr     0
#define SIFNUM_SmapDmaWrite         1
#define SIFNUM_SMAP_TX_DMA_END      0x2007
#define SIFNUM_SMAP_RX_DMA_BEGIN    0x2008
#define SIFNUM_SmapGetRxBufAddr     0
#define SIFNUM_SmapDmaRead          1
#define SIFNUM_SMAP_RX_DMA_END      0x2009

#define ATA_MAX_ENTRIES     256
#define ATA_BUFFER_SIZE     (512 * ATA_MAX_ENTRIES)

/* an ATA transfer: the EE areas a read sends the data to */
struct ata_dma_request {
	int command;            /* ATA command */
	int size;               /* bytes */
	int count;              /* entries of sdd */
	int devctrl;            /* written to the device control register when a read ends */
	sceSifDmaData sdd[ATA_MAX_ENTRIES];
};

#define SMAP_DMA_ENTRIES    10

/* The kernel sends only the first four words of an SMAP request. It keeps sdd for each frame. */
struct smap_dma_request {
	int command;            /* FIFO offset of the first frame */
	int size;               /* sum of frame lengths, each rounded up to four bytes */
	int count;              /* entries of sdd */
	int devctrl;            /* not used for SMAP */
	struct {
		u_int i_addr;       /* EE virtual address in the mapped IOP buffer */
		u_int f_addr;       /* FIFO address */
		u_int size;
		u_int sdd_misc;     /* the kernel's own */
	} sdd[SMAP_DMA_ENTRIES];
};

#endif /* DMARELAY_H */
