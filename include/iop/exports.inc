/*
 * The export table of an IOP library. RegisterLibraryEntries links it into
 * the loader's list, where the import tables of other modules find it by its
 * name and version; the entries are the addresses of the functions, by index.
 *
 *	EXPORT_START	rmman2, 0x0101
 *	EXPORT		start
 *	EXPORT_END
 */

	.equ	EXPORT_MAGIC, 0x41c00000

	.macro	EXPORT_START name, version
	.globl	_exp_\name
_exp_\name:
	.word	EXPORT_MAGIC		/* until registered, then the next library */
	.word	0			/* the import tables linked to it */
	.word	\version		/* and the loader's flags, 0 */
1:
	.ascii	"\name"		/* 8 characters, padded with zeros */
	.org	1b + 8
	.endm

	.macro	EXPORT func
	.word	\func
	.endm

	.macro	EXPORT_END
	.word	0
	.endm
