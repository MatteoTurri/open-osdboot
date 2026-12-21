#ifndef GS_H
#define GS_H

/*
 * The character screen on the display: GS setup, cells drawn with the
 * glyphs of a font, the palette and the blending of the display.
 */

struct font;
struct gs_screen;

/* GS memory and coordinate units */
#define GS_CLEAR_SIZE   1024    /* side of a 32-bit frame covering all GS memory */
#define GS_WIDTH_SHIFT  6
#define GS_WIDTH_UNIT   (1 << GS_WIDTH_SHIFT)  /* pixels per unit of buffer width */
#define GS_SUBPIXEL     16      /* coordinate units per pixel */

/* display modes */
#define DISPLAY_NTSC    0
#define DISPLAY_VESA    1       /* 640x480, 60 Hz */
#define DISPLAY_PAL     2

/* PMODE, but for its ALP field: the first read circuit alone, blended with
   the background color by the fixed alpha in ALP */
#define GS_PMODE_BLEND          0xa5
#define GS_PMODE_ALP_SHIFT      8
#define GS_PMODE_ALP_MAX        255

/* a position of gs_set_screen(): centered on the display */
#define GS_CENTER       ((int)0x80000000)

/* One character cell of a screen. */
struct cell {
	unsigned char attr;         /* CELL_* */
	unsigned char fg : 4;       /* palette indices */
	unsigned char bg : 4;
	unsigned short ch;
};

#define CELL_FOCUS      0x01    /* drawn blinking */
#define CELL_REVERSE    0x02    /* colors swapped */
#define CELL_HALF       0x04    /* foreground halfway to the background */
#define CELL_DIRTY      0x80    /* to be drawn again */

extern int gs_rate;             /* frames per second */

/* the GIF packet that clears the memory of the GS (gsclear.c) */
extern const unsigned long gs_clear_packet[];

int gs_init(int display, int bgcolor);
int gs_set_screen(struct font *font, int cols, int rows, int x, int y);
int gs_set_palette(int *palette);
void gs_set_alpha(int pct);
int gs_draw_screen(struct cell *cells);

/* Glyph drawing and GIF packet submission */
void gs_clear_mem(void);
int gs_draw_cell(struct cell *c, int x, int y);
void gs_draw_glyph(struct cell *c, struct gs_screen *g, int x, int y, int w, int h, unsigned char **data, int format);
void pkt_reset(void);
void pkt_send(void);
void gs_fill(int color);

#endif /* GS_H */
