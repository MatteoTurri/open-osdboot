/*
 * The programs osdboot carries, as the build makes them: the SBIOS
 * (mod234_ee), the IOP reset images, the IOP code iop_patch sends (lbbyee_stub)
 * and the launcher. Each starts on a cache line: the IOP pieces go by SIF DMA.
 */

	.data

	.balign	64
	.globl	mod234_ee, mod234_ee_end
mod234_ee:
	.incbin	"mod234_ee.bin"
mod234_ee_end:

	.balign	64
	.globl	modrt, modrt_end
modrt:
	.incbin	"modrt.bin"
modrt_end:

	.balign	64
	.globl	modlinux, modlinux_end
modlinux:
	.incbin	"modlinux.bin"
modlinux_end:

	.balign	64
	.globl	lbbyee_stub
lbbyee_stub:
	.incbin	"lbbyee_stub.bin"

	.balign	64
	.globl	launcher_start, launcher_end
launcher_start:
	.incbin	"launcher.bin"
launcher_end:
