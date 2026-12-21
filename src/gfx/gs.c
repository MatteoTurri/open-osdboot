/*
 * The GS side of the boot menu: display setup, the character screen sent
 * to the GS, fading and the font.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <eetypes.h>
#include <eekernel.h>
#include <eeregs.h>
#include <libdma.h>
#include <libgraph.h>
#include "gs.h"
#include "dispenv.h"
#include "font.h"
#include "boot/cpu.h"
#include "boot/dbg.h"

#ifdef GS_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

/* the offset of the uncached view of main memory */
#define UNCACHED_SEG    0x20000000

#define PKT_BUF_SIZE    0x80000
/* Reserve six quadwords for the transfer, nine for the sprite and one spare. */
#define PKT_GLYPH_OVERHEAD 0x100
#define GLYPH_MAX_STRIPS 10     /* equal-height strips, excluding any remainder */

#define GS_DISPLAY_WIDTH 640
#define GS_VESA_HEIGHT  480
#define GS_PAL_HEIGHT   512
#define GS_NTSC_HEIGHT  448

#define GIF_EOP         0x8000  /* in a GIF tag: the end of the packet */
#define GS_PIXEL_SIZE   4       /* in the texture buffer, PSMCT32 */
#define GS_BLOCK_PIXELS 64      /* PSMCT32 pixels per 256-byte texture block */
#define GS_TEX_LOG2     10      /* of the texture size, 1024 */
#define GLYPH_DIM_ALPHA 0x77    /* the weight of a GLYPH_RGBA_DIM pixel, of 0x80 */

/* a pixel position as the GS takes it: 12.4 fixed point, at the center of the pixel */
#define GS_XY(v)        ((v) * GS_SUBPIXEL + GS_SUBPIXEL / 2)

#define GLYPH_WIDTH(w)  (((w) + 1) & ~1)
#define GLYPH_BYTES(tw, h) \
    (((tw) * (h) * GS_PIXEL_SIZE + (EE_QUADWORD_SIZE - 1)) & ~(EE_QUADWORD_SIZE - 1))
#define FONT_GLYPH(f, ch) ((f)->glyphs[(f)->lookup != NULL ? (f)->lookup((f)->map, (ch)) : (ch)])

#define CMAP_SHADES     16
#define CHANNEL(c, shift) (((c) >> (shift)) & 0xff)
#define HALF_CHANNEL(fg, bg, shift) \
    (((CHANNEL(fg, shift) + CHANNEL(bg, shift)) / 2) << (shift))
#define CMAP_CHANNEL(fg, bg, i, shift) \
    ((CHANNEL(fg, shift) * (i) / CMAP_SHADES + CHANNEL(bg, shift) * (CMAP_SHADES - (i)) / CMAP_SHADES) << (shift))
#define COVERAGE_CHANNEL(fg, bg, weight, inv, shift) \
    ((CHANNEL(fg, shift) * (weight) + CHANNEL(bg, shift) * (inv)) >> 8)

/* RGBA alpha has seven fractional bits. */
#define BLEND_CHANNEL(src, bg, alpha, shift) \
    ((((src) - (int)CHANNEL(bg, shift)) * (alpha) >> 7) + (int)CHANNEL(bg, shift))
#define CAP_CHANNEL(n) ((n) < 256 ? (n) : 255)

/* The character screen on the display. */
struct gs_screen {
	sceDmaChan *dma;            /* of the GIF */
	int x, y;                   /* of the first cell, in pixels */
	int cols, rows;
	int bgcolor;
	struct font *font;
	int unused_1C;              /* unused, but part of the layout */
	int *palette;               /* the colors of the cells */
	struct cell *shown;         /* the cells on the display */
	int blink;                  /* gs_blink of the drawn cells */
};

/* One quadword of a packet. */
typedef union {
	u_long128 ul128;
	u_long ul64[2];
	u_int ui32[4];
} QWdata;

/* Drawing environment and clear, sent as one GIF packet. */
struct gs_env {
	sceGifTag giftag;
	sceGsDrawEnv1 draw;
	sceGsClear clear;
};

static struct gs_screen gs;
static unsigned int gs_fps;     /* gs_rate, for the blinking */
static sceGsDispEnv gs_disp;
static struct gs_env gs_env;
static char pkt_buf[2][PKT_BUF_SIZE];
static QWdata *pkt_ptr;
static u_long *pkt_giftag;
static int pkt_room;
static unsigned int cmap_fg, cmap_bg;   /* the colors cmap_colors was built for */
static unsigned int cmap_colors[CMAP_SHADES];
static int gs_tbp;              /* texture buffer after the frame buffer */
static int gs_tbw;
static struct font_map font_map;

unsigned int gs_frames = 0;     /* calls to gs_draw_screen */
int gs_blink = 0;               /* reverse focus cells this frame */
int gs_rate = 0;
int disp_w = GS_DISPLAY_WIDTH;
int disp_h = GS_VESA_HEIGHT;
int pkt_cur = 0;
int gs_cmap_valid = 0;          /* the 4-bit color table is built */

/* Colors of the 4-bit glyphs, as indices of the 16 shades from the
   background to the foreground. */
int cmap_tv[CMAP_SHADES] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
int cmap_vesa[CMAP_SHADES] = { 0, 0, 0, 1, 2, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
int *gs_cmap = cmap_tv;
int font_ready = 0;

/* Resets the GS for a display mode (DISPLAY_*) and
   clears the frame buffer to bgcolor. */
int gs_init(int display, int bgcolor)
{
	struct gs_screen *g = &gs;

	g->dma = sceDmaGetChan(SCE_DMA_GIF);
	g->bgcolor = bgcolor;
	g->x = 0;
	g->y = 0;
	g->rows = 0;
	g->cols = 0;
	g->font = NULL;
	g->palette = NULL;
	g->shown = NULL;
	sceGsResetPath();
	sceDmaReset(1);
	gs_clear_mem();
	switch (display) {
	case DISPLAY_VESA:
		gs_fps = 60;
		gs_rate = 60;
		disp_w = GS_DISPLAY_WIDTH;
		disp_h = GS_VESA_HEIGHT;
		gs_cmap = cmap_vesa;
		sceGsResetGraph(SCE_GS_INIT_RESET, SCE_GS_NOINTERLACE, SCE_GS_VESA1A, SCE_GS_FIELD);
		gs_def_dispenv(&gs_disp, SCE_GS_PSMCT32, disp_w, disp_h, 0, 0);
		DPRINTF(("gs_init: VESA %dx%d\n", disp_w, disp_h));
		break;
	case DISPLAY_PAL:
		gs_fps = 50;
		gs_rate = 50;
		disp_w = GS_DISPLAY_WIDTH;
		disp_h = GS_PAL_HEIGHT;
		gs_cmap = cmap_tv;
		sceGsResetGraph(SCE_GS_NOINIT, SCE_GS_INTERLACE, SCE_GS_PAL, SCE_GS_FIELD);
		sceGsSetDefDispEnv(&gs_disp, SCE_GS_PSMCT32, disp_w, disp_h, 0, 0);
		DPRINTF(("gs_init: PAL %dx%d\n", disp_w, disp_h));
		break;
	case DISPLAY_NTSC:
	default:
		gs_fps = 60;
		gs_rate = 60;
		disp_w = GS_DISPLAY_WIDTH;
		disp_h = GS_NTSC_HEIGHT;
		gs_cmap = cmap_tv;
		sceGsResetGraph(SCE_GS_NOINIT, SCE_GS_INTERLACE, SCE_GS_NTSC, SCE_GS_FIELD);
		sceGsSetDefDispEnv(&gs_disp, SCE_GS_PSMCT32, disp_w, disp_h, 0, 0);
		DPRINTF(("gs_init: NTSC %dx%d\n", disp_w, disp_h));
		break;
	}
	gs_tbp = (disp_w * disp_h + GS_BLOCK_PIXELS - 1) / GS_BLOCK_PIXELS;
	gs_tbw = (disp_w + GS_WIDTH_UNIT - 1) / GS_WIDTH_UNIT;
	gs_disp.pmode.EN1 = 0;
	gs_disp.pmode.EN2 = 0;
	sceGsPutDispEnv(&gs_disp);
	*(tGS_DISPFB2 *)GS_DISPFB1 = gs_disp.dispfb;
	*(tGS_DISPLAY2 *)GS_DISPLAY1 = gs_disp.display;

	SCE_GIF_CLEAR_TAG(&gs_env.giftag);
	gs_env.giftag.NLOOP += sceGsSetDefDrawEnv(&gs_env.draw, SCE_GS_PSMCT32, GS_CLEAR_SIZE, GS_CLEAR_SIZE, 0, 0);
	gs_env.draw.xyoffset1.OFY = 0;
	gs_env.draw.xyoffset1.OFX = 0;
	gs_env.giftag.NLOOP +=
	    sceGsSetDefClear(&gs_env.clear, 0, 0, 0, GS_CLEAR_SIZE, GS_CLEAR_SIZE, 0xff, 0xff, 0xff, 0xff, 0);
	gs_env.giftag.EOP = 1;
	gs_env.giftag.NREG = 1;
	gs_env.giftag.REGS0 = SCE_GIF_PACKED_AD;
	FlushCache(WRITEBACK_DCACHE);
	sceGsPutDrawEnv(&gs_env.giftag);

	SCE_GIF_CLEAR_TAG(&gs_env.giftag);
	gs_env.giftag.NLOOP += sceGsSetDefDrawEnv(&gs_env.draw, SCE_GS_PSMCT32, disp_w, disp_h, 0, 0);
	gs_env.draw.xyoffset1.OFY = 0;
	gs_env.draw.xyoffset1.OFX = 0;
	gs_env.giftag.NLOOP += sceGsSetDefClear(&gs_env.clear, 0, 0, 0, disp_w, disp_h, g->bgcolor, g->bgcolor >> 8,
	    g->bgcolor >> 16, g->bgcolor >> 24, 0);
	gs_env.giftag.EOP = 1;
	gs_env.giftag.NREG = 1;
	gs_env.giftag.REGS0 = SCE_GIF_PACKED_AD;
	FlushCache(WRITEBACK_DCACHE);
	sceGsPutDrawEnv(&gs_env.giftag);
	return 0;
}

/* Sets the size of the character screen and its place on the display;
   GS_CENTER centers it. */
int gs_set_screen(struct font *font, int cols, int rows, int x, int y)
{
	struct gs_screen *g = &gs;

	if (font == NULL) {
		return -1;
	}
	g->font = font;
	g->unused_1C = font->w * font->h * GS_PIXEL_SIZE;
	if (cols <= 0 || rows <= 0) {
		return -1;
	}
	g->cols = cols;
	g->rows = rows;
	if (x != GS_CENTER) {
		g->x = x;
	} else {
		g->x = (disp_w - font->w * cols) / 2;
	}
	if (y != GS_CENTER) {
		g->y = y;
	} else {
		g->y = (disp_h - g->font->h * rows) / 2;
	}
	if (g->shown != NULL) {
		free(g->shown);
	}
	g->shown = malloc(cols * rows * sizeof(struct cell));
	memset(g->shown, 0, cols * rows * sizeof(struct cell));
	return 0;
}

int gs_set_palette(int *palette)
{
	struct gs_screen *g = &gs;

	if (palette == NULL) {
		return -1;
	}
	g->palette = palette;
	return 0;
}

/* Sets the blending of the first read circuit, in percent. */
void gs_set_alpha(int pct)
{
	*GS_PMODE = pct * GS_PMODE_ALP_MAX / 100 << GS_PMODE_ALP_SHIFT | GS_PMODE_BLEND;
}

/* Packets are built in one of two buffers, through the uncached segment,
   while the other one is sent. */
void pkt_reset(void)
{
	pkt_ptr = (QWdata *)(pkt_buf[pkt_cur] + UNCACHED_SEG);
	pkt_giftag = NULL;
	pkt_room = sizeof(pkt_buf[0]);
}

void pkt_send(void)
{
	struct gs_screen *g = &gs;

	if (pkt_giftag != NULL) {
		*pkt_giftag |= GIF_EOP;
		sceDmaSync(g->dma, 0, 0);
		sceDmaSendN(g->dma, pkt_buf[pkt_cur],
		    ((char *)pkt_ptr - pkt_buf[pkt_cur] + (EE_QUADWORD_SIZE - 1)) / EE_QUADWORD_SIZE);
		pkt_cur = 1 - pkt_cur;
		pkt_reset();
	}
}

/* Draws the glyph at (x, y) and returns its width in columns on success. */
int gs_draw_cell(struct cell *c, int x, int y)
{
	struct gs_screen *g = &gs;
	struct font *font;
	struct glyph *glyph;
	unsigned char *data;
	div_t d;
	int w, h;
	int n, i;

	font = g->font;
	if (font == NULL) {
		return -1;
	}
	glyph = FONT_GLYPH(font, c->ch);
	data = glyph->data;         /* read before the NULL check */
	if (glyph == NULL) {
		dbg_printf("######### font not found, code=%x\n", c->ch);
		return 1;
	}
	w = glyph->cols * g->font->w;
	h = glyph->rows * g->font->h;
	n = (GLYPH_BYTES(GLYPH_WIDTH(w), h) + PKT_GLYPH_OVERHEAD) / PKT_BUF_SIZE * 2 + 1;
	d = div(h, n);
	if (n > GLYPH_MAX_STRIPS) {
		dbg_printf("######### too many packet send\n");
		return 1;
	}
	for (i = 0; i < n; i++) {
		gs_draw_glyph(c, g, x, y - h + d.quot * (i + 1), w, d.quot, &data, glyph->format);
	}
	if (d.rem != 0) {
		gs_draw_glyph(c, g, x, y, w, h - d.quot * i, &data, glyph->format);
	}
	return glyph->cols;
}

/* Advances *data by h rows and queues a sprite ending at the bottom of the cell at (x, y). */
void gs_draw_glyph(struct cell *c, struct gs_screen *g, int x, int y, int w, int h, unsigned char **data, int format)
{
	unsigned char *src;
	unsigned int *dst;
	unsigned char *dst8;
	unsigned int fg, bg;
	unsigned char bits;
	int inv;
	int tw, size, need;
	int i, j, a;

	bits = 0; /* redundant as written */
	tw = GLYPH_WIDTH(w);
	size = GLYPH_BYTES(tw, h);
	need = size + PKT_GLYPH_OVERHEAD;
	if (need > PKT_BUF_SIZE) {
		dbg_printf("######### too large font size\n");
		return;
	}
	if (pkt_room < need) {
		pkt_send();
	}
	pkt_room -= need;

	/* the transfer of the pixels to the texture buffer */
	*((u_long *)pkt_ptr)++ = SCE_GIF_SET_TAG(4, 0, 0, 0, SCE_GIF_PACKED, 1);
	*((u_long *)pkt_ptr)++ = SCE_GIF_PACKED_AD;
	if (format == GLYPH_RGBA_DIM) {
		*((u_long *)pkt_ptr)++ = SCE_GS_SET_BITBLTBUF(0, 0, SCE_GS_PSMCT24, gs_tbp, gs_tbw, SCE_GS_PSMCT24);
	} else {
		*((u_long *)pkt_ptr)++ = SCE_GS_SET_BITBLTBUF(0, 0, SCE_GS_PSMCT32, gs_tbp, gs_tbw, SCE_GS_PSMCT32);
	}
	*((u_long *)pkt_ptr)++ = SCE_GS_BITBLTBUF;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_TRXPOS(0, 0, 0, 0, 0);
	*((u_long *)pkt_ptr)++ = SCE_GS_TRXPOS;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_TRXREG(tw, h);
	*((u_long *)pkt_ptr)++ = SCE_GS_TRXREG;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_TRXDIR(0);
	*((u_long *)pkt_ptr)++ = SCE_GS_TRXDIR;
	*((u_long *)pkt_ptr)++ = SCE_GIF_SET_TAG(size >> EE_QUADWORD_SHIFT, 1, 0, 0, SCE_GIF_IMAGE, 0);
	*((u_long *)pkt_ptr)++ = 0;
	dst = (unsigned int *)pkt_ptr;
	pkt_ptr = (QWdata *)((char *)pkt_ptr + size);

	/* the colors of the cell */
	src = *data;
	inv = c->attr & CELL_REVERSE;
	if ((c->attr & CELL_FOCUS) && gs_blink) {
		inv = !inv;
	}
	if (inv) {
		fg = g->palette[c->bg];
		bg = g->palette[c->fg];
	} else {
		fg = g->palette[c->fg];
		bg = g->palette[c->bg];
	}
	if (c->attr & CELL_HALF) {
		fg = HALF_CHANNEL(fg, bg, 0) + HALF_CHANNEL(fg, bg, 8) + HALF_CHANNEL(fg, bg, 16)
		    + HALF_CHANNEL(fg, bg, 24);
	}

	/* the pixels, in the colors of the cell */
	switch (format) {
	case GLYPH_1BIT:
		for (i = 0; i < h; i++) {
			for (j = 0; j < tw; j++) {
				if ((j & 7) == 0) {
					bits = *src++;
				}
				if (bits & 0x80) {
					*dst++ = fg;
				} else {
					*dst++ = bg;
				}
				bits <<= 1;
			}
		}
		break;
	case GLYPH_4BIT:
		if (cmap_fg != fg || cmap_bg != bg || !gs_cmap_valid) {
			for (i = 0; i < CMAP_SHADES; i++) {
				cmap_colors[i] = CMAP_CHANNEL(fg, bg, i, 0) + CMAP_CHANNEL(fg, bg, i, 8)
				    + CMAP_CHANNEL(fg, bg, i, 16) + CMAP_CHANNEL(fg, bg, i, 24);
			}
		}
		cmap_fg = fg;
		cmap_bg = bg;
		gs_cmap_valid = 1;
		for (i = 0; i < h; i++) {
			for (j = 0; j < tw; j++) {
				if ((j & 1) == 0) {
					bits = *src++;
				}
				*dst++ = cmap_colors[gs_cmap[bits & 0xf]];
				bits >>= 4;
			}
		}
		break;
	case GLYPH_8BIT:
		dst8 = (unsigned char *)dst;
		for (i = 0; i < tw * h; i++) {
			a = 256 - *src;
			*dst8++ = COVERAGE_CHANNEL(fg, bg, *src, a, 0);
			*dst8++ = COVERAGE_CHANNEL(fg, bg, *src, a, 8);
			*dst8++ = COVERAGE_CHANNEL(fg, bg, *src, a, 16);
			*dst8++ = COVERAGE_CHANNEL(fg, bg, *src, a, 24);
			src++;
		}
		break;
	case GLYPH_RGBA_DIM:
		dst8 = (unsigned char *)dst;
		bg = g->bgcolor;
		for (i = 0; i < tw * h; i++) {
			int n;

			a = GLYPH_DIM_ALPHA;
			n = BLEND_CHANNEL(*src++, bg, a, 0);
			*dst8++ = CAP_CHANNEL(n);
			n = BLEND_CHANNEL(*src++, bg, a, 8);
			*dst8++ = CAP_CHANNEL(n);
			n = BLEND_CHANNEL(*src++, bg, a, 16);
			*dst8++ = CAP_CHANNEL(n);
			*dst8++ = *src++;
		}
		break;
	case GLYPH_RGBA:
		dst8 = (unsigned char *)dst;
		bg = g->bgcolor;
		for (i = 0; i < tw * h; i++) {
			int n;

			a = src[3];
			n = BLEND_CHANNEL(*src++, bg, a, 0);
			*dst8++ = CAP_CHANNEL(n);
			n = BLEND_CHANNEL(*src++, bg, a, 8);
			*dst8++ = CAP_CHANNEL(n);
			n = BLEND_CHANNEL(*src++, bg, a, 16);
			*dst8++ = CAP_CHANNEL(n);
			*dst8++ = *src++;
		}
		break;
	}
	*data = src;

	/* the sprite that draws them */
	pkt_giftag = (u_long *)pkt_ptr;
	pkt_ptr->ul64[0] = SCE_GIF_SET_TAG(8, 0, 0, 0, SCE_GIF_PACKED, 1);
	pkt_ptr->ul64[1] = SCE_GIF_PACKED_AD;
	pkt_ptr++;
	if (format == GLYPH_RGBA_DIM) {
		*((u_long *)pkt_ptr)++ =
		    SCE_GS_SET_TEX0(gs_tbp, gs_tbw, SCE_GS_PSMCT24, GS_TEX_LOG2, GS_TEX_LOG2, 1, 1, 0, 0, 0, 0, 0);
	} else {
		*((u_long *)pkt_ptr)++ =
		    SCE_GS_SET_TEX0(gs_tbp, gs_tbw, SCE_GS_PSMCT32, GS_TEX_LOG2, GS_TEX_LOG2, 1, 1, 0, 0, 0, 0, 0);
	}
	*((u_long *)pkt_ptr)++ = SCE_GS_TEX0_1;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_TEX1(0, 0, 0, 0, 0, 0, 0);
	*((u_long *)pkt_ptr)++ = SCE_GS_TEX1_1;
	*((u_long *)pkt_ptr)++ = 0;
	*((u_long *)pkt_ptr)++ = SCE_GS_TEXFLUSH;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_PRIM(SCE_GS_PRIM_SPRITE, 0, 1, 0, 0, 0, 1, 0, 0);
	*((u_long *)pkt_ptr)++ = SCE_GS_PRIM;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_UV(0, 0);
	*((u_long *)pkt_ptr)++ = SCE_GS_UV;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_XYZ(GS_XY(x), GS_XY(y - h + g->font->h), 0);
	*((u_long *)pkt_ptr)++ = SCE_GS_XYZ2;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_UV(w * GS_SUBPIXEL, h * GS_SUBPIXEL);
	*((u_long *)pkt_ptr)++ = SCE_GS_UV;
	*((u_long *)pkt_ptr)++ = SCE_GS_SET_XYZ(GS_XY(x + w), GS_XY(y + g->font->h), 0);
	*((u_long *)pkt_ptr)++ = SCE_GS_XYZ2;
}

/* Draws the cells that changed since the last frame, and the focus cells
   when they blink. */
int gs_draw_screen(struct cell *cells)
{
	struct gs_screen *g = &gs;
	struct cell *c, *s;
	struct glyph *now, *was;
	int redraw;
	int x, y, i, j, n;
	int px, py;

	gs_blink = ++gs_frames / (gs_fps / 2) & 1;
	redraw = 0;
	if (gs_blink != g->blink) {
		g->blink = gs_blink;
		redraw = 1;
	}
	gs_cmap_valid = 0;
	pkt_reset();

	/* a glyph that gets smaller leaves cells to clear */
	c = cells;
	s = g->shown;
	for (y = 0; y < g->rows; y++) {
		for (x = 0; x < g->cols; x++, c++, s++) {
			if (memcmp(s, c, sizeof(struct cell)) == 0) {
				continue;
			}
			now = FONT_GLYPH(g->font, c->ch);
			was = FONT_GLYPH(g->font, s->ch);
			if (was == NULL) {
				continue;
			}
			if (now->cols < was->cols || now->rows < was->rows) {
				for (j = y; j >= 0 && y - was->rows < j; j--) {
					for (i = x; i < g->cols && i < x + was->cols; i++) {
						g->shown[j * g->cols + i].attr |= CELL_DIRTY;
					}
				}
			}
		}
	}

	py = g->y;
	for (y = 0; y < g->rows; y++) {
		px = g->x;
		for (x = 0; x < g->cols; x += n) {
			c = &cells[y * g->cols + x];
			s = &g->shown[y * g->cols + x];
			if (memcmp(s, c, sizeof(struct cell)) != 0 || (redraw && (c->attr & CELL_FOCUS))) {
				n = gs_draw_cell(c, px, py);
				memcpy(s, c, n * sizeof(struct cell));
			} else {
				n = 1;
			}
			px += n * g->font->w;
		}
		py += g->font->h;
	}
	pkt_send();
	return 0;
}

#if OSDBOOT_DEBUG
/* Shows color alone on the whole display, 0xBBGGRR: both read circuits off. */
void gs_fill(int color)
{
	*GS_PMODE = SCE_GS_SET_PMODE(0, 0, 1, 0, 0, 0, 0);
	*GS_BGCOLOR = color;
}
#endif

/* Sets up a font from its glyphs; the code '?' is shown for missing codes. */
int font_init(struct font *font, int w, int h, struct glyph *glyphs, int count)
{
	int i, n, max;

	if (font_ready) {
		return -1;
	}
	font_ready = 1;
	font->w = w;
	font->h = h;
	font->lookup = font_glyph;
	font_map.missing = 0;
	max = 0;
	for (i = 0; i < count; i++) {
		n = font_glyph(NULL, glyphs[i].code);
		if (max < n) {
			max = n;
		}
		if (glyphs[i].code == '?') {
			font_map.missing = i;
		}
	}
	font->map = &font_map;
	font_map.max_index = max;
	font->glyphs = malloc(max * sizeof(*font->glyphs) + sizeof(*font->glyphs));
	if (font->glyphs == NULL) {
		return -1;
	}
	for (i = 0; i <= max; i++) {
		font->glyphs[i] = &glyphs[font_map.missing];
	}
	for (i = 0; i < count; i++) {
		font->glyphs[font_glyph(NULL, glyphs[i].code)] = &glyphs[i];
	}
	return 0;
}

void gs_clear_mem(void)
{
	VSync();
	sceGsPutDrawEnv((sceGifTag *)gs_clear_packet);
	sceGsSyncPath(0, 0);
}

/* the glyph of byte 0, past the rows JIS X 0208 assigns */
#define FONT_BYTE_BASE  0x208d
/* the first byte of a JIS row or cell, and the cells of a row */
#define JIS_FIRST       0x21
#define JIS_ROW_LEN     94

/* Returns the glyph of a character code: one byte, or two of JIS X 0208
   (EUC, or JIS). */
int font_glyph(struct font_map *map, int code)
{
	int i;

	if (code < 0x100) {
		i = code + FONT_BYTE_BASE;
	} else {
		code &= 0x7f7f;
		i = ((code >> 8) - JIS_FIRST) * JIS_ROW_LEN + (code & 0xff) - JIS_FIRST;
	}
	if (i < 0 || (map != NULL && map->max_index < i)) {
		i = map != NULL ? map->missing : 0;
	}
	return i;
}
