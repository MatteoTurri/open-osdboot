/*
 * sif_stop: resets the SIF before the jump into the kernel, which sets it
 * up again: a word in IOP memory, the flags of both sides, the control
 * register and the SIF's interrupt.
 */

	.set	noat
	.set	noreorder

	.equ	IOP_SIF_WORD, 0xbc0003e0	/* IOP memory 0x3e0, uncached */
	.equ	SBUS_MSFLG, 0xb000f220		/* flags of the EE to the IOP */
	.equ	SBUS_SMFLG, 0xb000f230		/* flags of the IOP to the EE */
	.equ	SBUS_CTRL, 0xb000f240
	.equ	INTC_STAT, 0xb000f000
	.equ	INTC_SBUS, 0x2

	.text
	.align	3
	.globl	sif_stop
	.ent	sif_stop
sif_stop:
	li	$8, IOP_SIF_WORD
	li	$9, 0x200
	sw	$9, 0($8)
	sync
	lw	$0, 0($8)		/* read back, for the write to reach the IOP */
	sync

	li	$8, SBUS_MSFLG
	li	$9, 0x80000000
	sw	$9, 0($8)
	sync

	li	$8, SBUS_CTRL
	li	$9, 0x100
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sw	$9, 0($8)
	sync
	li	$9, 0x40100
	sw	$9, 0($8)
	sync

	li	$8, SBUS_SMFLG
	li	$10, 0x40000000		/* written 1 clears */
	sw	$10, 0($8)
	sync

	li	$8, INTC_STAT
	addi	$9, $0, INTC_SBUS	/* written 1 clears */
	sw	$9, 0($8)
	sync

	jr	$31
	nop
	.end	sif_stop
