/* libgraph: frame buffer layout, drawing coordinates and path polling. */

#ifndef LIBGRAPH_GRAPH_H
#define LIBGRAPH_GRAPH_H

#include <libgraph.h>

#define GS_PAGE_WIDTH_SHIFT 6
#define GS_PAGE_WIDTH (1 << GS_PAGE_WIDTH_SHIFT)
#define GS_FBW(w) ((((w) + GS_PAGE_WIDTH - 1) >> GS_PAGE_WIDTH_SHIFT) & 0x3f)
#define GS_PSM_MASK 0xf  /* only the low four bits are passed to DISPFB, FRAME and ZBUF */
#define GS_IS_16BIT(psm) ((psm) & SCE_GS_PSMCT16)

#define GS_XY_SHIFT 4   /* 12.4 fixed point */
#define GS_ZTEST(ztst) SCE_GS_SET_TEST(0, 0, 0, 0, 0, 0, 1, (ztst) & 3)

#define GS_SYNC_TIMEOUT 0x1000000

#define SET_DRAW_ZTEST(test, ztest) { \
    if (ztest) { \
        (test) = GS_ZTEST(ztest); \
    } else { \
        (test) = GS_ZTEST(SCE_GS_ZALWAYS); \
    } \
}

#endif /* LIBGRAPH_GRAPH_H */
