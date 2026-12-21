/* The IOP library functions LOADCORE calls, linked by LOADCORE itself at its start. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT		QueryMemSize, 6
	IMPORT_END
