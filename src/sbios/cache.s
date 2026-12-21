/*
 * Maintenance of the whole of the R5900's caches, by index: the data cache
 * is two ways of 64 lines of 64 bytes, the instruction cache two ways of
 * 128 lines. Each routine starts on a line of its own.
 *
 *	FlushCache(int op)	0 writes back the data cache, 1 invalidates
 *				it, 2 invalidates the instruction cache,
 *				anything else invalidates both
 *	InvalidICache(void)	invalidates the instruction cache and flushes
 *				the branch target buffer
 *	WriteBackDCache(void)	writes back and invalidates the data cache
 *	InvalidDCache(void)	invalidates the data cache without writing back
 *
 * The operations of FlushCache() are those of WRITEBACK_DCACHE,
 * INVALIDATE_DCACHE, INVALIDATE_ICACHE and INVALIDATE_CACHE of the EE
 * kernel's FlushCache().
 */

	.set	noreorder
	.set	noat

	.text
	.align	6
	.globl	FlushCache
	.ent	FlushCache
FlushCache:
	ori	$1, $0, 1
	beq	$0, $4, WriteBackDCache
	ori	$2, $0, 2
	beq	$1, $4, InvalidDCache
	nop
	beq	$2, $4, InvalidICache
	nop
	addiu	$29, $29, -16
	sw	$31, 0($29)
	jal	InvalidDCache
	nop
	jal	InvalidICache
	nop
	lw	$31, 0($29)
	jr	$31
	addiu	$29, $29, 16
	.end	FlushCache

	.align	6
	.globl	InvalidICache
	.ent	InvalidICache
InvalidICache:
	li	$8, 0
1:
	sync.p
	cache	0x07, 0($8)		/* IXIN: invalidate, way 0 */
	cache	0x07, 1($8)		/* way 1 */
	sync.p
	addiu	$8, $8, 64
	slti	$9, $8, 0x2000
	bne	$9, $0, 1b
	nop
	cache	0x0c, 0($0)		/* BFH: flush the branch target buffer */
	sync.p
	jr	$31
	nop
	.end	InvalidICache

	.align	6
	.globl	WriteBackDCache
	.ent	WriteBackDCache
WriteBackDCache:
	li	$8, 0
1:
	sync
	cache	0x14, 0($8)		/* DXWBIN: write back and invalidate, way 0 */
	sync
	cache	0x14, 1($8)		/* way 1 */
	sync
	addiu	$8, $8, 64
	slti	$9, $8, 0x1000
	bne	$9, $0, 1b
	nop
	jr	$31
	nop
	.end	WriteBackDCache

	.align	6
	.globl	InvalidDCache
	.ent	InvalidDCache
InvalidDCache:
	li	$8, 0
1:
	sync
	cache	0x16, 0($8)		/* DXIN: invalidate, way 0 */
	cache	0x16, 1($8)		/* way 1 */
	sync
	addiu	$8, $8, 64
	slti	$9, $8, 0x1000
	bne	$9, $0, 1b
	nop
	jr	$31
	nop
	.end	InvalidDCache
