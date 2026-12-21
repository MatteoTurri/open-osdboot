/* The IOP library functions LIBSD calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		ReleaseIntrHandler, 5
	IMPORT		EnableIntr, 6
	IMPORT		DisableIntr, 7
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT		QueryIntrContext, 23
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		FlushDcache, 5
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifDmaStat, 8
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		bzero, 17
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		DelayThread, 33
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		DeleteEventFlag, 5
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		iClearEventFlag, 9
	IMPORT		WaitEventFlag, 10
	IMPORT_END
