/* The IOP library functions STDIO calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		look_ctype_table, 8
	IMPORT		prnt, 18
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		read, 6
	IMPORT		write, 7
	IMPORT		GetDevType, 22
	IMPORT_END
