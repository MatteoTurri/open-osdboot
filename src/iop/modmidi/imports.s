/* The libraries MODMIDI imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	loadcore, 0x0102
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0102
	IMPORT		look_ctype_table, 8
	IMPORT		strlen, 27
	IMPORT		strncmp, 29
	IMPORT		strtol, 36
	IMPORT_END
