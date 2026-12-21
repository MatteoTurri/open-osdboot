/*
 * The built-in font. The boot screen uses '@' for the PlayStation 2 logo
 * and '?' for missing characters.
 */

#include <stddef.h>
#include <string.h>
#include "font.h"
#include "boot/dbg.h"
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

#if OSDBOOT_DEBUG
/* with the characters of the debug log after them (dbgfont.c) */
static struct glyph font_debug_glyphs[ARRAY_COUNT(font_default_glyphs) + 0x80];
#endif

struct font *font_builtin(void)
{
	struct glyph *glyphs;
	int count;

	glyphs = font_default_glyphs;
	count = ARRAY_COUNT(font_default_glyphs);
#if OSDBOOT_DEBUG
	memcpy(font_debug_glyphs, glyphs, sizeof(font_default_glyphs));
	glyphs = font_debug_glyphs;
	count += dbgfont_glyphs(glyphs + count);
#endif
	if (font_init(&font_default, FONT_CELL_W, FONT_CELL_H, glyphs, count) != 0) {
		return NULL;
	}
	return &font_default;
}
