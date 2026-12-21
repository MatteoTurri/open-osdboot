/* The IOP library functions EESYNC2 calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifSetSMFlag, 24
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		QueryBootMode, 12
	IMPORT		AddRebootNotifyHandler, 20
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		open, 4
	IMPORT		close, 5
	IMPORT		lseek, 8
	IMPORT_END

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT_END
