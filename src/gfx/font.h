#ifndef FONT_H
#define FONT_H

/*
 * Fonts of the character screen: glyphs and the code map.
 */

/* A glyph: its size in cells of the character screen, its pixel format
   and its bitmap. */
struct glyph {
	int cols, rows;
	int format;                 /* GLYPH_* */
	int code;
	unsigned char *data;
};

/* Glyph pixel formats. */
#define GLYPH_1BIT      0       /* foreground or background, high bit first */
#define GLYPH_4BIT      1       /* indices into gs_cmap, low nibble first */
#define GLYPH_8BIT      2       /* coverage, blends background to foreground */
#define GLYPH_RGBA      3       /* color, faded to the screen by its alpha */
#define GLYPH_RGBA_DIM  4       /* color, dimmed towards the screen */

struct font_map {
	int max_index;      /* last valid index in font->glyphs */
	int missing;        /* fallback index in the source glyph array */
};

struct font {
	int w, h;                   /* of a cell, in pixels */
	struct glyph **glyphs;      /* by glyph number */
	int (*lookup)(struct font_map *map, int code);
	struct font_map *map;
};

struct font *font_builtin(void);
int font_init(struct font *font, int w, int h, struct glyph *glyphs, int count);
int font_glyph(struct font_map *map, int code);
int dbgfont_glyphs(struct glyph *glyphs);

#endif /* FONT_H */
