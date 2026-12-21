/* libgraph: Z buffer placement in GS memory. */

#include "graph.h"

#define GS_PAGE_HEIGHT_32 32
#define GS_PAGE_HEIGHT_16 (2 * GS_PAGE_HEIGHT_32)

/* Returns the Z buffer page after one frame buffer in interlaced field mode or two otherwise. */
short sceGszbufaddr(short psm, short w, short h)
{
	sceGsGParam *gp = sceGsGetGParam();
	int fbw = (w + GS_PAGE_WIDTH - 1) / GS_PAGE_WIDTH;
	int fbh;

	if (GS_IS_16BIT(psm)) {
		fbh = (h + GS_PAGE_HEIGHT_16 - 1) / GS_PAGE_HEIGHT_16;
	} else {
		fbh = (h + GS_PAGE_HEIGHT_32 - 1) / GS_PAGE_HEIGHT_32;   /* 24- and 32-bit pixels */
	}
	if (gp->sceGsInterMode == SCE_GS_INTERLACE && gp->sceGsFFMode == SCE_GS_FIELD) {
		return fbw * fbh;
	}
	return fbw * fbh * 2;
}
