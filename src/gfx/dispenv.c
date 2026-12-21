/*
 * Display and double-buffer environments of the GS, after the libgraph
 * defaults, for the VESA and DTV display modes.
 */

#include <stdio.h>
#include "dispenv.h"
#include "gs.h"

/* DISPLAY counts horizontal units after magnification. Its sizes and
   magnification factors are stored one less than their actual values. */
#define DISPLAY_MODE(dx, dy, x, y, mag, width, height) \
    SCE_GS_SET_DISPLAY(((dx) * (mag) + (x)) & 0xfff, ((dy) + (y)) & 0xfff, \
        (mag) - 1, 0, (width) * (mag) - 1, (height) - 1)

#define DISPFB_PSM_SHIFT 15
#define DISPFB_FBW_SHIFT 9
#define GS_DRAW_CENTER  2048
#define DRAW_QWC        (sizeof(sceGsDrawEnv1) / sizeof(u_long128))
#define CLEAR_QWC       (sizeof(sceGsClear) / sizeof(u_long128))

/* The video mode fixes the display size. w sets the frame buffer stride. */
void gs_def_dispenv(sceGsDispEnv *disp, short psm, short w, short h, short dx, short dy)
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
	*(u_long *)&disp->dispfb = (u_long)(psm & 0xf) << DISPFB_PSM_SHIFT
	    | (u_long)(((w + (GS_WIDTH_UNIT - 1)) >> GS_WIDTH_SHIFT) & 0x3f) << DISPFB_FBW_SHIFT;
	if (gp->sceGsOutMode == SCE_GS_VESA1A) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 276UL, 34, 2, 640, 480);
	} else if (gp->sceGsOutMode == SCE_GS_VESA1B) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 324UL, 30, 2, 640, 480);
	} else if (gp->sceGsOutMode == SCE_GS_VESA1C) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 356UL, 18, 2, 640, 480);
	} else if (gp->sceGsOutMode == SCE_GS_VESA1D) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 260UL, 27, 2, 640, 480);
	} else if (gp->sceGsOutMode == SCE_GS_VESA2A) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 388UL, 23, 2, 800, 600);
	} else if (gp->sceGsOutMode == SCE_GS_VESA2B) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 420UL, 26, 2, 800, 600);
	} else if (gp->sceGsOutMode == SCE_GS_VESA2C) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 356UL, 28, 2, 800, 600);
	} else if (gp->sceGsOutMode == SCE_GS_VESA2D) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 468UL, 23, 2, 800, 600);
	} else if (gp->sceGsOutMode == SCE_GS_VESA2E) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 420UL, 29, 2, 800, 600);
	} else if (gp->sceGsOutMode == SCE_GS_VESA3B) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 580UL, 34, 2, 1024, 768);
	} else if (gp->sceGsOutMode == SCE_GS_VESA3C) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 268UL, 34, 1, 1024, 768);
	} else if (gp->sceGsOutMode == SCE_GS_VESA3D) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 260UL, 30, 1, 1024, 768);
	} else if (gp->sceGsOutMode == SCE_GS_VESA3E) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 292UL, 38, 1, 1024, 768);
	} else if (gp->sceGsOutMode == SCE_GS_VESA4A) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 348UL, 40, 1, 1280, 1024);
	} else if (gp->sceGsOutMode == SCE_GS_VESA4B) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 380UL, 40, 1, 1280, 1024);
	} else if (gp->sceGsOutMode == SCE_GS_DTV480P) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 232UL, 35, 2, 720, 480);
	} else if (gp->sceGsOutMode == SCE_GS_DTV1080I) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 238UL, 40, 1, 1920, 1080);
	} else if (gp->sceGsOutMode == SCE_GS_DTV720P) {
		*(u_long *)&disp->display = DISPLAY_MODE(dx, dy, 302UL, 24, 1, 1280, 720);
	} else {
		printf("sceGsDefDispEnvV:Not support displaymode for %d!!\n", gp->sceGsOutMode);
	}
	*(u_long *)&disp->bgcolor = 0;
}

void gs_def_dbuff(sceGsDBuff *db, short psm, short w, short h, short ztest, short zpsm, short clear)
{
	sceGsGParam *gp = sceGsGetGParam();
	short fbp;

	gs_def_dispenv(&db->disp[0], psm, w, h, 0, 0);
	gs_def_dispenv(&db->disp[1], psm, w, h, 0, 0);
	sceGsSetDefDrawEnv(&db->draw0, psm, w, h, ztest, zpsm);
	sceGsSetDefDrawEnv(&db->draw1, psm, w, h, ztest, zpsm);
	if (clear) {
		sceGsSetDefClear(&db->clear0, ztest, GS_DRAW_CENTER - (w >> 1), GS_DRAW_CENTER - (h >> 1), w, h, 0, 0,
		    0, 0, 0);
		sceGsSetDefClear(&db->clear1, ztest, GS_DRAW_CENTER - (w >> 1), GS_DRAW_CENTER - (h >> 1), w, h, 0, 0,
		    0, 0, 0);
	}
	SCE_GIF_CLEAR_TAG(&db->giftag0);
	db->giftag0.NLOOP = clear ? DRAW_QWC + CLEAR_QWC : DRAW_QWC;
	db->giftag0.EOP = 1;
	db->giftag0.NREG = 1;
	db->giftag0.REGS0 = SCE_GIF_PACKED_AD;
	SCE_GIF_CLEAR_TAG(&db->giftag1);
	db->giftag1.NLOOP = clear ? DRAW_QWC + CLEAR_QWC : DRAW_QWC;
	db->giftag1.EOP = 1;
	db->giftag1.NREG = 1;
	db->giftag1.REGS0 = SCE_GIF_PACKED_AD;
	/* Outside field mode, two frame buffers precede the Z buffer. */
	fbp = sceGszbufaddr(psm, w, h);
	if ((gp->sceGsInterMode == SCE_GS_INTERLACE && gp->sceGsFFMode == SCE_GS_FRAME)
	    || gp->sceGsInterMode == SCE_GS_NOINTERLACE) {
		db->disp[1].dispfb.FBP = fbp >> 1;
		db->draw0.frame1.FBP = fbp >> 1;
	}
}
