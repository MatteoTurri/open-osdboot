/* libgraph: path synchronization and timeout diagnostics. */

#include <stdio.h>
#include <eeregs.h>
#include "graph.h"

#define VPU_STAT_VBS1_M     (0x01 << 8)     /* VU1 is running */
#define VIF1_BUSY           (VIF1_STAT_FQC_M | VIF1_STAT_VPS_M)
#define GIF_STAT_APATH_M    (0x03 << GIF_STAT_APATH_O)

/* busy bits for nonzero mode */
#define GS_PATH_DMA1    0x01
#define GS_PATH_DMA2    0x02
#define GS_PATH_VIF1    0x04
#define GS_PATH_VU1     0x08
#define GS_PATH_GIF     0x10

#define GS_SYNC_FAILED(msg) { \
    printf(msg); \
    printf("\t<D1_CHCR=%08x:", *D1_CHCR); \
    printf("D1_TADR=%08x:", *D1_TADR); \
    printf("D1_MADR=%08x:", *D1_MADR); \
    printf("D1_QWC=%08x>\r\n", *D1_QWC); \
    printf("\t<D2_CHCR=%08x:", *D2_CHCR); \
    printf("D2_TADR=%08x:", *D2_TADR); \
    printf("D2_MADR=%08x:", *D2_MADR); \
    printf("D2_QWC=%08x>\r\n", *D2_QWC); \
    printf("\t<VIF1_STAT=%08x:", *VIF1_STAT); \
    printf("GIF_STAT=%08x>\r\n", *GIF_STAT); \
    return -1; \
}

/* Waits in mode 0 or returns the busy mask in other modes.
   All five waits share a fixed poll count. The timeout argument is ignored. */
int sceGsSyncPath(int mode, u_short timeout)
{
	u_int count = 0;
	u_int vpu_stat;
	int busy;

	if (mode == 0) {
		while (*D1_CHCR & D_CHCR_STR_M) {
			if (count++ > GS_SYNC_TIMEOUT) {
				GS_SYNC_FAILED("sceGsSyncPath: DMA Ch.1 does not terminate\r\n");
			}
		}
		while (*D2_CHCR & D_CHCR_STR_M) {
			if (count++ > GS_SYNC_TIMEOUT) {
				GS_SYNC_FAILED("sceGsSyncPath: DMA Ch.2 does not terminate\r\n");
			}
		}
		while (*VIF1_STAT & VIF1_BUSY) {
			if (count++ > GS_SYNC_TIMEOUT) {
				GS_SYNC_FAILED("sceGsSyncPath: VIF1 does not terminate\r\n");
			}
		}
		for (;;) {
			__asm__ __volatile__("cfc2.ni %0, $vi29" : "=r"(vpu_stat));
			if (!(vpu_stat & VPU_STAT_VBS1_M)) {
				break;
			}
			if (count++ > GS_SYNC_TIMEOUT) {
				GS_SYNC_FAILED("sceGsSyncPath: VU1 does not terminate\r\n");
			}
		}
		while (*GIF_STAT & GIF_STAT_APATH_M) {
			if (count++ > GS_SYNC_TIMEOUT) {
				GS_SYNC_FAILED("sceGsSyncPath: GIF does not terminate\r\n");
			}
		}
		return 0;
	}
	busy = 0;
	if (*D1_CHCR & D_CHCR_STR_M) {
		busy |= GS_PATH_DMA1;
	}
	if (*D2_CHCR & D_CHCR_STR_M) {
		busy |= GS_PATH_DMA2;
	}
	if (*VIF1_STAT & VIF1_BUSY) {
		busy |= GS_PATH_VIF1;
	}
	__asm__ __volatile__("cfc2.ni %0, $vi29" : "=r"(vpu_stat));
	if (vpu_stat & VPU_STAT_VBS1_M) {
		busy |= GS_PATH_VU1;
	}
	if (*GIF_STAT & GIF_STAT_APATH_M) {
		busy |= GS_PATH_GIF;
	}
	return busy;
}
