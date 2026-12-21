/* libgraph: default drawing environment for context 1. */

#include "graph.h"

#define GS_DRAW_CENTER 2048
#define GS_DRAW_OFFSET(size) ((GS_DRAW_CENTER - (long)((size) >> 1)) << GS_XY_SHIFT)

/* Returns the packet length in quadwords. A zero ztest masks depth writes and lets every pixel pass. */
int sceGsSetDefDrawEnv(sceGsDrawEnv1 *draw, short psm, short w, short h, short ztest, short zpsm)
{
	draw->frame1addr = SCE_GS_FRAME_1;
	*(u_long *)&draw->frame1 = SCE_GS_SET_FRAME(0, GS_FBW(w), psm & GS_PSM_MASK, 0);
	draw->zbuf1addr = SCE_GS_ZBUF_1;
	if (ztest == 0) {
		draw->zbuf1 = SCE_GS_SET_ZBUF(sceGszbufaddr(psm, w, h), zpsm & GS_PSM_MASK, 1);
	} else {
		draw->zbuf1 = SCE_GS_SET_ZBUF(sceGszbufaddr(psm, w, h), zpsm & GS_PSM_MASK, 0);
	}
	draw->xyoffset1addr = SCE_GS_XYOFFSET_1;
	*(u_long *)&draw->xyoffset1 = SCE_GS_SET_XYOFFSET(GS_DRAW_OFFSET(w), GS_DRAW_OFFSET(h));
	draw->scissor1addr = SCE_GS_SCISSOR_1;
	draw->scissor1 = SCE_GS_SET_SCISSOR(0, w - 1, 0, h - 1);
	draw->prmodecontaddr = SCE_GS_PRMODECONT;
	draw->prmodecont.AC = 1;
	draw->colclampaddr = SCE_GS_COLCLAMP;
	draw->colclamp.CLAMP = 1;
	draw->dtheaddr = SCE_GS_DTHE;
	if (GS_IS_16BIT(psm)) {
		draw->dthe.DTHE = 1;
	} else {
		draw->dthe.DTHE = 0;
	}
	draw->test1addr = SCE_GS_TEST_1;
	SET_DRAW_ZTEST(draw->test1, ztest);
	__asm__ __volatile__("sync.l");
	return sizeof(sceGsDrawEnv1) / sizeof(u_long128);
}
