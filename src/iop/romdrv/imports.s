/* The IOP library functions ROMDRV calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT_END
