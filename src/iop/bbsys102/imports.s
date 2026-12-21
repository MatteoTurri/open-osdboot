/* The libraries BBSYS102 imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdReadClock, 24
	IMPORT_END

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		GetSystemTime, 34
	IMPORT_END
