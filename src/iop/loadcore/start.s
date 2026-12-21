/*
 * LOADCORE: the entry from the reset code, with the interrupts off and the
 * boot parameters in a0. The stack starts below the top of the memory.
 */

	.set	noreorder
	.set	noat
	.text

	.equ	FRAME, 0x40		/* the space start leaves above the stack */

/* void start(boot_params *bp) */
	.globl	start
	.ent	start
start:
	mtc0	$0, $12		/* Status */
	lw	$2, 0($4)		/* bp->memsize, in MB */
	nop
	sll	$29, $2, 20
	addiu	$29, $29, -FRAME
	addu	$30, $29, $0
	.set	reorder
	la	$28, _gp
	j	loadcore_start
	.end	start
