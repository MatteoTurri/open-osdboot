/* The IOP library functions DEV9 calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		QueryBootMode, 12
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		DelayThread, 33
	.if	OSDBOOT_DEBUG
	IMPORT		GetSystemTime, 34
	IMPORT		SysClock2USec, 40
	.endif
	IMPORT_END

	.if	OSDBOOT_DEBUG
	IMPORT_START	sysclib, 0x0103
	IMPORT		sprintf, 19
	IMPORT		strcmp, 22
	IMPORT		strcpy, 23
	IMPORT		strlen, 27
	IMPORT		vsprintf, 42
	IMPORT_END
	.endif

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT_END

	IMPORT_START	dmacman, 0x0102
	IMPORT		dmac_set_dpcr2, 16
	IMPORT		dmac_get_dpcr2, 17
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		EnableIntr, 6
	IMPORT		DisableIntr, 7
	IMPORT		CpuDisableIntr, 8
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END
