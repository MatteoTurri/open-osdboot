/* The IOP library functions CDVDSTM calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		ReleaseLibraryEntries, 7
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT		QueryIntrContext, 23
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		DelayThread, 33
	IMPORT		iSetAlarm, 36
	IMPORT		CancelAlarm, 37
	IMPORT		iCancelAlarm, 38
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		SetEventFlag, 6
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		iClearEventFlag, 9
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		DeleteSema, 5
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifDmaStat, 8
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT_END

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdSync, 11
	IMPORT		sceCdGetDiskType, 12
	IMPORT		sceCdBreak, 39
	IMPORT		sceCdNop, 46
	IMPORT		sceCdstm0Cb, 48
	IMPORT		sceCdstm1Cb, 49
	IMPORT		sceCdSC, 50
	IMPORT		sceCdStStop, 61
	IMPORT		sceCdRE, 114
	IMPORT_END
