/*
 * The packet that clears the memory of the GS: a black sprite over a
 * 1024x1024 frame at the start of it, sent before the screen is set up.
 */

#include <eetypes.h>
#include <libgraph.h>
#include "gs.h"
#include "boot/cpu.h"

#define CLEAR_REGS      13      /* A+D pairs after the GIF tag */
#define ZBUF_PSM_Z32    0       /* four-bit depth format in ZBUF */

/* clang-format off */
const u_long gs_clear_packet[(1 + CLEAR_REGS) * 2] __attribute__((aligned(EE_CACHE_LINE_SIZE))) = {
	SCE_GIF_SET_TAG(CLEAR_REGS, 1, 0, 0, SCE_GIF_PACKED, 1), SCE_GIF_PACKED_AD,
	SCE_GS_SET_FRAME(0, GS_CLEAR_SIZE / GS_WIDTH_UNIT, SCE_GS_PSMCT32, 0), SCE_GS_FRAME_1,
	SCE_GS_SET_ZBUF(0, ZBUF_PSM_Z32, 1), SCE_GS_ZBUF_1,
	SCE_GS_SET_XYOFFSET(0, 0), SCE_GS_XYOFFSET_1,
	SCE_GS_SET_SCISSOR(0, GS_CLEAR_SIZE - 1, 0, GS_CLEAR_SIZE - 1), SCE_GS_SCISSOR_1,
	SCE_GS_SET_PRMODECONT(1), SCE_GS_PRMODECONT,
	SCE_GS_SET_SCANMSK(0), SCE_GS_SCANMSK,
	SCE_GS_SET_COLCLAMP(1), SCE_GS_COLCLAMP,
	SCE_GS_SET_DTHE(0), SCE_GS_DTHE,
	SCE_GS_SET_TEST(0, 0, 0, 0, 0, 0, 1, SCE_GS_ZALWAYS), SCE_GS_TEST_1,
	SCE_GS_SET_PRIM(SCE_GS_PRIM_SPRITE, 0, 0, 0, 0, 0, 1, 0, 0), SCE_GS_PRIM,
	SCE_GS_SET_RGBAQ(0, 0, 0, 0, 0), SCE_GS_RGBAQ,
	SCE_GS_SET_XYZ(0, 0, 0), SCE_GS_XYZ2,
	SCE_GS_SET_XYZ(GS_CLEAR_SIZE * GS_SUBPIXEL, GS_CLEAR_SIZE * GS_SUBPIXEL, 0), SCE_GS_XYZ2,
};
/* clang-format on */
