/*
 * The launcher's startup code: clears .bss, makes the main thread with its
 * stack and the heap, initialises libkernl and calls main() with the
 * arguments the kernel left in _args.
 */

	.set	noat
	.set	noreorder

/* argc, argv[16] and the strings they point to */
	.equ	ARG_SIZ, 4 + 16 * 4 + 256

	.text
	.globl	_start
	.ent	_start
_start:
	nop
	nop

/* clear .bss, a quadword at a time */
	lui	$2, %hi(_fbss)
	lui	$3, %hi(_end)
	addiu	$2, $2, %lo(_fbss)
	addiu	$3, $3, %lo(_end)
1:
	sq	$0, 0($2)
	nop
	sltu	$1, $2, $3
	nop
	nop
	bne	$1, $0, 1b
	addiu	$2, $2, 16

/* SetupThread(_gp, _stack, _stack_size, _args, _root): returns the stack pointer */
	lui	$4, %hi(_gp)
	lui	$5, %hi(_stack)
	lui	$6, %hi(_stack_size)
	lui	$7, %hi(_args)
	lui	$8, %hi(_root)
	addiu	$4, $4, %lo(_gp)
	addiu	$5, $5, %lo(_stack)
	addiu	$6, $6, %lo(_stack_size)
	addiu	$7, $7, %lo(_args)
	addiu	$8, $8, %lo(_root)
	move	$28, $4
	addiu	$3, $0, 60
	syscall
	move	$29, $2

/* SetupHeap(_end, _heap_size) */
	lui	$4, %hi(_end)
	lui	$5, %hi(_heap_size)
	addiu	$4, $4, %lo(_end)
	addiu	$5, $5, %lo(_heap_size)
	addiu	$3, $0, 61
	syscall

	jal	_InitSys
	nop

	jal	FlushCache
	move	$4, $0

/* main(argc, argv), then Exit() with what it returns */
	ei
	lui	$2, %hi(_args)
	addiu	$2, $2, %lo(_args)
	lw	$4, 0($2)
	jal	main
	addiu	$5, $2, 4

	j	Exit
	move	$4, $2
	.end	_start

	.align	3
	.globl	_exit
	.ent	_exit
_exit:
	j	Exit
	move	$4, $0
	.end	_exit

/* where the main thread goes when it returns: ExitThread() */
	.align	3
	.ent	_root
_root:
	addiu	$3, $0, 35
	syscall
	jr	$31
	nop
	.end	_root

	.bss
	.align	6
_args:
	.space	ARG_SIZ
