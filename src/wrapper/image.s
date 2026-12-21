/* Encrypted osdboot image, quadword aligned. image_end is one past the last byte. */

	.data
	.align	4
	.globl	image_start
image_start:
	.incbin	"image.bin"
	.globl	image_end
image_end:
