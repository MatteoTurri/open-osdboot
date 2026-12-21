/* The libraries UDNL imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		QueryMemSize, 6
	IMPORT		QueryBlockTopAddress, 9
	IMPORT		QueryBlockSize, 10
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuDisableIntr, 8
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memset, 14
	IMPORT		strncmp, 29
	IMPORT		strtoul, 38
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		SleepThread, 24
	IMPORT_END
