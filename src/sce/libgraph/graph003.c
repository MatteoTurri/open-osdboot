/* libgraph: default display settings for NTSC and PAL. */

#include <stdio.h>
#include "graph.h"

#define NTSC_X 0x27cUL
#define NTSC_Y 25
#define PAL_X 0x290UL
#define PAL_Y 36
#define TV_LINE_CLOCKS 2560
#define TV_MAGH(w) ((TV_LINE_CLOCKS + (w) - 1) / (w))

#define DISPFB_PSM_SHIFT 15
#define DISPFB_FBW_SHIFT 9

/* DISPLAY counts horizontal positions in clocks. Sizes and magnification are stored minus one. */
#define TV_DISPLAY(dx, dy, x, y, magh, w, h) \
    ((u_long)((magh) - 1) << 23 | (u_long)((h) - 1) << 44 | \
     (((dx) * (magh) + (x)) & 0xfff) | (u_long)(((dy) + (y)) & 0xfff) << 12 | \
     (u_long)((magh) * (w) - 1) << 32) /* NOTE: bug: the 12-bit DY mask lets negative positions set bit 0 of MAGH */

void sceGsSetDefDispEnv(sceGsDispEnv *disp, short psm, short w, short h, short dx, short dy)
{
	sceGsGParam *gp = sceGsGetGParam();

	*(u_long *)&disp->pmode = SCE_GS_SET_PMODE(0, 1, 1, 1, 1, 0, 0);
	if (gp->sceGsInterMode != SCE_GS_NOINTERLACE) {
		if (gp->sceGsFFMode != SCE_GS_FIELD) {
			*(u_long *)&disp->smode2 = SCE_GS_SET_SMODE2(SCE_GS_INTERLACE, SCE_GS_FRAME, 0);
		} else {
			*(u_long *)&disp->smode2 = SCE_GS_SET_SMODE2(SCE_GS_INTERLACE, SCE_GS_FIELD, 0);
		}
	} else {
		*(u_long *)&disp->smode2 = SCE_GS_SET_SMODE2(SCE_GS_NOINTERLACE, SCE_GS_FRAME, 0);
	}
	/* frame buffer at page 0 */
	*(u_long *)&disp->dispfb =
	    (u_long)(psm & GS_PSM_MASK) << DISPFB_PSM_SHIFT | (u_long)GS_FBW(w) << DISPFB_FBW_SHIFT;
	/* interlacing doubles the vertical origin and, in frame mode, the display height */
	if (gp->sceGsOutMode == SCE_GS_NTSC) {
		if (gp->sceGsInterMode == SCE_GS_INTERLACE) {
			int magh = TV_MAGH(w);

			*(u_long *)&disp->display = TV_DISPLAY(dx, dy, NTSC_X, NTSC_Y * 2, magh, w,
			    gp->sceGsFFMode != SCE_GS_FIELD ? h * 2 : h);
		} else {
			int magh = TV_MAGH(w);

			*(u_long *)&disp->display = TV_DISPLAY(dx, dy, NTSC_X, NTSC_Y, magh, w, h);
		}
	} else if (gp->sceGsOutMode == SCE_GS_PAL) {
		if (gp->sceGsInterMode == SCE_GS_INTERLACE) {
			int magh = TV_MAGH(w);

			*(u_long *)&disp->display =
			    TV_DISPLAY(dx, dy, PAL_X, PAL_Y * 2, magh, w, gp->sceGsFFMode != SCE_GS_FIELD ? h * 2 : h);
		} else {
			int magh = TV_MAGH(w);

			*(u_long *)&disp->display = TV_DISPLAY(dx, dy, PAL_X, PAL_Y, magh, w, h);
		}
	} else {
		printf("sceGsDefDispEnv:Not support displaymode for %d!!\n", gp->sceGsOutMode);
	}
	*(u_long *)&disp->bgcolor = SCE_GS_SET_BGCOLOR(0, 0, 0);
}
