/*
 * The SBIOS, linked at 0 from the relocatable object of its sources (ld -r):
 * ld_boot copies it to the top of memory and relocates it there. The data
 * starts on a cache line, as the DMA buffers in .bss do, and the read-only
 * data comes last. ld puts the sections not named here after those like
 * them: .fini, the 24 zero bytes the Kit's ld leaves after the code, after
 * .text, and .reginfo after .rodata.
 */
SECTIONS
{
	.text 0 : { *(.text) }
	. = ALIGN(64);
	.data : { *(.data) }
	.bss : { *(.bss) *(COMMON) }
	.rodata : { *(.rodata) }
}
