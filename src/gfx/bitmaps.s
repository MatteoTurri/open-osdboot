/*
 * The bitmaps of the font built in (src/gfx/font.c), taken from the original
 * file by tools/extract.py.
 */

	.data
	.balign	8
	.globl	font_space, font_question, font_logo
font_space:
	.incbin	"orig/font.bin", 0, 0x88
font_question:
	.incbin	"orig/font.bin", 0x88, 0x88
font_logo:
	.incbin	"orig/font.bin", 0x110
