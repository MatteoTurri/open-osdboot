/* void FlushCache(int operation)
 * EE kernel call 100 in $3. The wrapper passes WRITEBACK_DCACHE (0)
 * or INVALIDATE_ICACHE (2) in $4. */

	.set	noat
	.set	noreorder

	.text
	.align	6
	.globl	FlushCache
	.ent	FlushCache
FlushCache:
	addiu	$3, $0, 100
	syscall
	jr	$31
	nop
	.end	FlushCache
