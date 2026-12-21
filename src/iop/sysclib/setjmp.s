/*
 * SYSCLIB: setjmp() and longjmp(), which keep and restore the registers a
 * function preserves for its caller, its stack and its return address.
 */

	.set	noreorder
	.set	noat
	.text

/* the words of a jmp_buf */
	.equ	JB_RA, 0x00
	.equ	JB_SP, 0x04
	.equ	JB_FP, 0x08
	.equ	JB_S0, 0x0c
	.equ	JB_S1, 0x10
	.equ	JB_S2, 0x14
	.equ	JB_S3, 0x18
	.equ	JB_S4, 0x1c
	.equ	JB_S5, 0x20
	.equ	JB_S6, 0x24
	.equ	JB_S7, 0x28
	.equ	JB_GP, 0x2c

/* int setjmp(jmp_buf env): returns 0, and once more the value longjmp() passes */
	.globl	setjmp
	.ent	setjmp
setjmp:
	sw	$31, JB_RA($4)
	sw	$28, JB_GP($4)
	sw	$29, JB_SP($4)
	sw	$30, JB_FP($4)
	sw	$16, JB_S0($4)
	sw	$17, JB_S1($4)
	sw	$18, JB_S2($4)
	sw	$19, JB_S3($4)
	sw	$20, JB_S4($4)
	sw	$21, JB_S5($4)
	sw	$22, JB_S6($4)
	sw	$23, JB_S7($4)
	addu	$2, $0, $0
	jr	$31
	nop
	.end	setjmp

/* void longjmp(jmp_buf env, int val): returns from setjmp() again, with val as it is, 0 included */
	.globl	longjmp
	.ent	longjmp
longjmp:
	lw	$31, JB_RA($4)
	lw	$28, JB_GP($4)
	lw	$29, JB_SP($4)
	lw	$30, JB_FP($4)
	lw	$16, JB_S0($4)
	lw	$17, JB_S1($4)
	lw	$18, JB_S2($4)
	lw	$19, JB_S3($4)
	lw	$20, JB_S4($4)
	lw	$21, JB_S5($4)
	lw	$22, JB_S6($4)
	lw	$23, JB_S7($4)
	addu	$2, $5, $0
	jr	$31
	nop
	.end	longjmp
