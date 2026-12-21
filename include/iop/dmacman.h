/* dmacman: the IOP's DMA controller. */

#ifndef IOP_DMACMAN_H
#define IOP_DMACMAN_H

#include <types.h>

/* the registers of a channel */
void dmac_ch_set_madr(u_int ch, u_int val);
u_int dmac_ch_get_madr(u_int ch);
void dmac_ch_set_bcr(u_int ch, u_int val);
void dmac_ch_set_chcr(u_int ch, u_int val);
u_int dmac_ch_get_chcr(u_int ch);

/* the priority and enable registers of the channels */
void dmac_set_dpcr(u_int val);
u_int dmac_get_dpcr(void);
void dmac_set_dpcr2(u_int val);
u_int dmac_get_dpcr2(void);

/* channels */
#define IOP_DMAC_CDVD       3       /* from the drive */
#define IOP_DMAC_SIO2in     11      /* to SIO2 */
#define IOP_DMAC_SIO2out    12      /* from SIO2 */

/* DPCR: the enable bit of the channel from the drive */
#define DPCR_DMA3_EN        0x00008000

/* CHCR */
#define DMAC_CHCR_BLOCK     0x00000200  /* transfer in blocks */
#define DMAC_CHCR_TR        0x01000000  /* the transfer is running */

/* the direction of a transfer */
#define DMAC_TO_MEM         0
#define DMAC_FROM_MEM       1

/* Sets up a transfer of count blocks of size words between addr and a channel. */
int sceSetSliceDMA(u_int ch, void *addr, u_int size, u_int count, int dir);
void sceStartDMA(u_int ch);
void sceSetDMAPriority(u_int ch, u_int pri);
void sceEnableDMAChannel(u_int ch);
void sceDisableDMAChannel(u_int ch);

#endif /* IOP_DMACMAN_H */
