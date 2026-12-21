/* libgraph: sprite packet for clearing a rectangle. */

#include "graph.h"

#define GS_Q_ONE 0x3f800000  /* 1.0f */

/* Restores the requested depth test after the sprite. Returns the packet length in quadwords. */
int sceGsSetDefClear(sceGsClear *cp, short ztest, short x, short y, short w, short h, u_char r, u_char g, u_char b,
    u_char a, u_int z)
{
	cp->testaaddr = SCE_GS_TEST_1;
	cp->testa = GS_ZTEST(SCE_GS_ZALWAYS);
	cp->primaddr = SCE_GS_PRIM;
	cp->prim = SCE_GS_PRIM_SPRITE;
	cp->rgbaqaddr = SCE_GS_RGBAQ;
	cp->rgbaq = SCE_GS_SET_RGBAQ(r, g, b, a, GS_Q_ONE);
	cp->xyz2aaddr = SCE_GS_XYZ2;
	cp->xyz2a = SCE_GS_SET_XYZ(x << GS_XY_SHIFT, y << GS_XY_SHIFT, z);
	cp->xyz2baddr = SCE_GS_XYZ2;
	cp->xyz2b = SCE_GS_SET_XYZ((x + w) << GS_XY_SHIFT, (y + h) << GS_XY_SHIFT, z);
	cp->testbaddr = SCE_GS_TEST_1;
	SET_DRAW_ZTEST(cp->testb, ztest);
	__asm__ __volatile__("sync.l");
	return sizeof(sceGsClear) / sizeof(u_long128);
}
