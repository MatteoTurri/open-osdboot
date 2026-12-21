/* The packed image of the modules a reset image boots with: image.bin, made by tools/iopimg.py. */

	.data
	.globl	image
image:
	.incbin	"image.bin"
	.globl	image_end
image_end:
