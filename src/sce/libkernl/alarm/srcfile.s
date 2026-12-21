/*
 * The alarm calls InitAlarm copies into the kernel (config/srcfile.ld), linked
 * into both programs.
 */

	.data
	.balign	16
	.globl	srcfile, srcfile_end
srcfile:
	.incbin	"srcfile.bin"
srcfile_end:
