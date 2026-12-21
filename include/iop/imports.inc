/*
 * Import tables of an IOP module. The loader finds each table by its magic
 * word, links it to the library of that name and version, and turns each stub
 * into a jump to the export of the index in its second instruction.
 *
 *	IMPORT_START	thbase, 0x0101
 *	IMPORT		CreateThread, 4
 *	IMPORT_END
 */

	.equ	IMPORT_MAGIC, 0x41e00000

	.macro	IMPORT_START name, version
	.word	IMPORT_MAGIC
	.word	0			/* the loader's link */
	.word	\version
1:
	.ascii	"\name"		/* 8 bytes, padded with zeros */
	.org	1b + 8
	.endm

	.macro	IMPORT func, index
	.globl	\func
	.type	\func, @function
\func:
	jr	$31
	addiu	$0, $0, \index
	.endm

	.macro	IMPORT_END
	.word	0
	.word	0
	.endm
