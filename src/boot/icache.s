/*
 * icache_flush: runs through 16 KB of nops, the size of the instruction
 * cache, and two lines more, so that no line of the program is left in it
 * when the kernel is started.
 */

	.set	noat
	.set	noreorder

	.text
	.align	3
	.globl	icache_flush
	.ent	icache_flush
icache_flush:
	.rept	(16384 + 128) / 4
	nop
	.endr
	jr	$31
	nop
	.end	icache_flush
