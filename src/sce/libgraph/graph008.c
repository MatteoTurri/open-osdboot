/* libgraph: GIF packet submission by DMA. */

#include <stdio.h>
#include <eeregs.h>
#include "graph.h"

#define SPR_SEG         0x70000000  /* scratchpad segment */
#define DMA_ADDR_MASK   0x0fffffff

/* Starts DMA channel 2 with one tag quadword and one A+D quadword per loop. */
int sceGsPutDrawEnv(sceGifTag *giftag)
{
	u_int count = 0;

	while (*D2_CHCR & D_CHCR_STR_M) {
		if (count++ > GS_SYNC_TIMEOUT) {
			printf("sceGsPutDrawEnv: DMA Ch.2 does not terminate\r\n");
			return -1;
		}
	}
	*D2_QWC = giftag->NLOOP + 1;
	if (((u_int)giftag & SPR_SEG) == SPR_SEG) {
		*D2_MADR = ((u_int)giftag & DMA_ADDR_MASK) | D_MADR_SPR_M;
	} else {
		*D2_MADR = (u_int)giftag & DMA_ADDR_MASK;
	}
	*D2_CHCR = D_CHCR_STR_M | D_CHCR_DIR_M;
	return 0;
}
