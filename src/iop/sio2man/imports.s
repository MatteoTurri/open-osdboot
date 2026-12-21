/* The IOP library functions SIO2MAN calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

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

	IMPORT_START	dmacman, 0x0102
	IMPORT		sceSetSliceDMA, 28
	IMPORT		sceStartDMA, 32
	IMPORT		sceSetDMAPriority, 33
	IMPORT		sceEnableDMAChannel, 34
	IMPORT		sceDisableDMAChannel, 35
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		StartThread, 6
	IMPORT		GetThreadId, 20
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		SetEventFlag, 6
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	sysclib, 0x0102
	IMPORT		look_ctype_table, 8
	IMPORT		strncmp, 29
	IMPORT		strtol, 36
	IMPORT_END
