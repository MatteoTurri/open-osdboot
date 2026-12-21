/*
 * The built-in font. The boot screen uses '@' for the PlayStation 2 logo
 * and '?' for missing characters.
 */

#include <stddef.h>
#include "font.h"
#include "boot/util.h"

static struct font font_default;

/* the cell of the font, in pixels */
#define FONT_CELL_W     11
#define FONT_CELL_H     22

/* Bitmap rows include a padding pixel for odd widths. */
extern unsigned char font_space[];
extern unsigned char font_question[];
extern unsigned char font_logo[];

static struct glyph font_default_glyphs[] = {
	{ 1, 1, GLYPH_4BIT, ' ', font_space },
	{ 1, 1, GLYPH_4BIT, '?', font_question },
	{ 35, 3, GLYPH_8BIT, '@', font_logo },
};

struct font *font_builtin(void)
{
	if (font_init(&font_default, FONT_CELL_W, FONT_CELL_H, font_default_glyphs, ARRAY_COUNT(font_default_glyphs))
	    != 0) {
		return NULL;
	}
	return &font_default;
}
