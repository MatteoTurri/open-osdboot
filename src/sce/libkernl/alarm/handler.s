/*
 * The passage of AlarmHandler to an alarm's handler in user mode and back.
 *
 * CallHandler(entry, handler, id, target, arg) keeps the return address and
 * the stack of the kernel and returns from the exception to entry in user
 * mode, with the handler in $3 and its three arguments in $4-$6; the code at
 * entry calls the handler and makes syscall -8, whose entry is
 * ReturnFromHandler: back in kernel mode with interrupts off, it returns from
 * CallHandler.
 */

	.set	noat
	.set	noreorder

	.text
	.align	5
	.globl	CallHandler
	.ent	CallHandler
CallHandler:
	lui	$26, %hi(handler_ra)
	sw	$31, %lo(handler_ra)($26)
	lui	$26, %hi(handler_sp)
	sw	$29, %lo(handler_sp)($26)
	mtc0	$4, $14			/* EPC */
	sync.p
	move	$3, $5
	move	$4, $6
	move	$5, $7
	move	$6, $8
	mfc0	$26, $12		/* Status: EXL, user mode */
	ori	$26, $26, 0x12
	mtc0	$26, $12
	sync.p
	eret
	.end	CallHandler

	.align	3
	.globl	ReturnFromHandler
	.ent	ReturnFromHandler
ReturnFromHandler:
	mfc0	$1, $12			/* Status: IE and EXL off, kernel mode */
	li	$26, ~0x1b
	and	$1, $1, $26
	mtc0	$1, $12
	sync.p
	lui	$26, %hi(handler_ra)
	lw	$31, %lo(handler_ra)($26)
	lui	$26, %hi(handler_sp)
	jr	$31
	lw	$29, %lo(handler_sp)($26)
	.end	ReturnFromHandler

	.bss
	.align	4
handler_ra:
	.space	16
handler_sp:
	.space	16
