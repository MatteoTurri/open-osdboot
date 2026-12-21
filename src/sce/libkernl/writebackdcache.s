/*
 * libkernl: sceSifWriteBackDCache(void *addr, int size), which writes the
 * data cache lines over [addr, addr + size) back to memory and invalidates
 * them, before the IOP reads the area by DMA.
 */

	.set	noat
	.set	noreorder

	.text
	.align	3
	.globl	sceSifWriteBackDCache
	.ent	sceSifWriteBackDCache
sceSifWriteBackDCache:
	li	$25, 0xffffffc0		/* a 64-byte line */
	blez	$5, 4f
	addu	$10, $4, $5
	and	$8, $4, $25		/* the first line */
	addiu	$10, $10, -1
	and	$9, $10, $25		/* the last line */
	subu	$10, $9, $8
	srl	$11, $10, 6
	addiu	$11, $11, 1		/* the number of lines */
	andi	$9, $11, 7
	beq	$9, $0, 2f
	srl	$10, $11, 3

/* the lines over a multiple of eight, one at a time */
1:
	sync
	cache	0x18, 0($8)
	sync
	addiu	$9, $9, -1
	nop				/* the R5900 needs a loop longer than six instructions */
	bgtz	$9, 1b
	addiu	$8, $8, 64

/* the others eight at a time */
2:
	beq	$10, $0, 4f
3:
	addiu	$10, $10, -1
	sync
	cache	0x18, 0($8)
	sync
	cache	0x18, 64($8)
	sync
	cache	0x18, 128($8)
	sync
	cache	0x18, 192($8)
	sync
	cache	0x18, 256($8)
	sync
	cache	0x18, 320($8)
	sync
	cache	0x18, 384($8)
	sync
	cache	0x18, 448($8)
	sync
	bgtz	$10, 3b
	addiu	$8, $8, 512

4:
	jr	$31
	nop
	jr	$31
	.end	sceSifWriteBackDCache
