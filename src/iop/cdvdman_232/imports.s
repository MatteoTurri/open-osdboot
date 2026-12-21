/* The IOP library functions CDVDMAN calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		QueryBootMode, 12
	IMPORT		SetRebootTimeLibraryHandlingMode, 27
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		ReleaseIntrHandler, 5
	IMPORT		EnableIntr, 6
	IMPORT		DisableIntr, 7
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT		QueryIntrContext, 23
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	dmacman, 0x0102
	IMPORT		dmac_ch_set_madr, 4
	IMPORT		dmac_ch_get_madr, 5
	IMPORT		dmac_ch_set_bcr, 6
	IMPORT		dmac_ch_set_chcr, 8
	IMPORT		dmac_ch_get_chcr, 9
	IMPORT		dmac_set_dpcr, 14
	IMPORT		dmac_get_dpcr, 15
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		GetThreadId, 20
	IMPORT		DelayThread, 33
	IMPORT		SetAlarm, 35
	IMPORT		iSetAlarm, 36
	IMPORT		CancelAlarm, 37
	IMPORT		iCancelAlarm, 38
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		DeleteEventFlag, 5
	IMPORT		SetEventFlag, 6
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		iClearEventFlag, 9
	IMPORT		WaitEventFlag, 10
	IMPORT		PollEventFlag, 11
	IMPORT		ReferEventFlagStatus, 13
	IMPORT		iReferEventFlagStatus, 14
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		SignalSema, 6
	IMPORT		iSignalSema, 7
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		strcat, 20
	IMPORT		strcmp, 22
	IMPORT		strcpy, 23
	IMPORT		strlen, 27
	IMPORT		strncmp, 29
	IMPORT		strncpy, 30
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT		devctl, 31
	IMPORT_END
