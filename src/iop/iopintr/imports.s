/* The IOP library functions IOPINTR calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		EnableIntr, 6
	IMPORT		CpuEnableIntr, 9
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		StartThread, 6
	IMPORT		SleepThread, 24
	IMPORT_END
