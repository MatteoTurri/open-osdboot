/*
 * Wrapper startup. Clears .bss, sets up gp and the stack, writes back
 * the data cache and enables interrupts before calling main().
 */

	.set	noat
	.set	noreorder

	.text
	.globl	_start
	.ent	_start
_start:
	nop
	nop

/* The loop clears the quadword at _end even when .bss is empty. */
1:
	lui	$2, %hi(_fbss)
	lui	$3, %hi(_end)
	addiu	$2, $2, %lo(_fbss)
	addiu	$3, $3, %lo(_end)
2:
	sq	$0, 0($2)
	nop
	sltu	$1, $2, $3
	nop
	nop
	bne	$1, $0, 2b
	addiu	$2, $2, 16

	lui	$28, %hi(_gp)
	lui	$29, %hi(_stack)
	addiu	$28, $28, %lo(_gp)
	addiu	$29, $29, %lo(_stack)

	jal	FlushCache
	move	$4, $0		/* WRITEBACK_DCACHE */

	ei
	jal	main
	nop
	j	1b		/* unreachable once main hands control to osdboot */
	.end	_start
