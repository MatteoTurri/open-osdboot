/* The IOP library functions USBD calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT_END

	IMPORT_START	loadcore, 0x0102
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		ReleaseIntrHandler, 5
	IMPORT		EnableIntr, 6
	IMPORT		DisableIntr, 7
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		ChangeThreadPriority, 14
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		DeleteEventFlag, 5
	IMPORT		SetEventFlag, 6
	IMPORT		iSetEventFlag, 7
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		DeleteSema, 5
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	sysclib, 0x0102
	IMPORT		bcopy, 16
	IMPORT		bzero, 17
	IMPORT_END
