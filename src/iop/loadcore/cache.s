/*
 * LOADCORE: the flushes of the IOP's caches and the setting of its cache
 * control register. All run uncached with interrupts off. The flushes also
 * disable DMA.
 */

	.set	noreorder
	.set	noat
	.text

	.equ	SBUS_CTRL, 0xbf801450	/* the IOP's control of SBUS; bit 0, the SIF, is off during the flush */
	.equ	SBUS_CTRL_SIF, 0x01
	.equ	DMA_DMACEN, 0xbf801578	/* the DMA enable, among the registers of the second controller */
	.equ	CACHE_CTRL, 0xfffe0130	/* the cache control register */
	.equ	KSEG1, 0xa0000000
	.equ	SR_ISC, 0x00010000	/* Status: stores go to the cache, isolated */

	.equ	CCR_ICACHE, 0x0c04	/* stores reach the tags of the instruction cache */
	.equ	CCR_DCACHE, 0x00c4	/* stores reach the tags of the data cache */
	.equ	ICACHE_SIZE, 0x1000
	.equ	DCACHE_SIZE, 0x400

/* a store to a device register, and the read that waits for it to complete */
	.macro	STORE reg, addr
	lui	$1, %hi(\addr)
	sw	\reg, %lo(\addr)($1)
	.endm

	.macro	SYNC addr
	lui	$1, %hi(\addr)
	lw	$0, %lo(\addr)($1)
	.endm

/*
 * Clears the tags of the cache CCR selects, one store per 16-byte line, in
 * size bytes from address 0, and restores what it changed. $8 keeps Status.
 */
	.macro	FLUSH ccr, size
	mfc0	$8, $12
	nop
	lui	$12, %hi(1f)		/* on, uncached, through KSEG1 */
	addiu	$12, $12, %lo(1f)
	lui	$1, %hi(KSEG1)
	or	$12, $12, $1
	jr	$12
1:
	mtc0	$0, $12		/* interrupts off */
	nop
	nop
	lui	$14, %hi(SBUS_CTRL)
	lw	$14, %lo(SBUS_CTRL)($14)
	nop
	addiu	$15, $0, ~SBUS_CTRL_SIF
	and	$9, $14, $15
	STORE	$9, SBUS_CTRL
	SYNC	SBUS_CTRL
	lui	$15, %hi(DMA_DMACEN)
	lw	$15, %lo(DMA_DMACEN)($15)
	STORE	$0, DMA_DMACEN
	SYNC	DMA_DMACEN
	lui	$13, %hi(CACHE_CTRL)
	lw	$13, %lo(CACHE_CTRL)($13)
	addiu	$9, $0, \ccr
	STORE	$9, CACHE_CTRL
	lui	$12, %hi(SR_ISC)
	mtc0	$12, $12
	nop
	nop
	addiu	$10, $0, 0
	addiu	$11, $0, \size - 0x80
2:
	sw	$0, 0x00($10)
	sw	$0, 0x10($10)
	sw	$0, 0x20($10)
	sw	$0, 0x30($10)
	sw	$0, 0x40($10)
	sw	$0, 0x50($10)
	sw	$0, 0x60($10)
	sw	$0, 0x70($10)
	bne	$10, $11, 2b
	addi	$10, $10, 0x80
	mtc0	$0, $12
	nop
	STORE	$13, CACHE_CTRL
	SYNC	CACHE_CTRL
	nop
	STORE	$15, DMA_DMACEN
	SYNC	DMA_DMACEN
	STORE	$14, SBUS_CTRL
	SYNC	SBUS_CTRL
	mtc0	$8, $12
	nop
	jr	$31
	nop
	.endm

/* void FlushIcache(void) */
	.globl	FlushIcache
	.ent	FlushIcache
FlushIcache:
	FLUSH	CCR_ICACHE, ICACHE_SIZE
	.end	FlushIcache

/* void FlushDcache(void) */
	.globl	FlushDcache
	.ent	FlushDcache
FlushDcache:
	FLUSH	CCR_DCACHE, DCACHE_SIZE
	.end	FlushDcache

/* void SetCacheCtrl(u_int val): writes the cache control register, uncached and with the interrupts off */
	.globl	SetCacheCtrl
	.ent	SetCacheCtrl
SetCacheCtrl:
	mfc0	$8, $12
	nop
	lui	$12, %hi(1f)
	addiu	$12, $12, %lo(1f)
	lui	$1, %hi(KSEG1)
	or	$12, $12, $1
	jr	$12
1:
	mtc0	$0, $12
	nop
	STORE	$4, CACHE_CTRL
	SYNC	CACHE_CTRL
	nop
	mtc0	$8, $12
	nop
	jr	$31
	nop
	.end	SetCacheCtrl
