/* The IOP library functions MCMAN calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		ReleaseLibraryEntries, 7
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	sio2man, 0x0203
	IMPORT		sio2_mc_transfer_init, 24
	IMPORT		sio2_transfer, 25
	IMPORT		sio2_transfer_reset, 26
	IMPORT		sio2_mtap_change_slot, 57
	IMPORT		sio2_mtap_get_slot_max2, 59
	IMPORT_END

	IMPORT_START	sysclib, 0x0102
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		strcat, 20
	IMPORT		strcmp, 22
	IMPORT		strcpy, 23
	IMPORT		strlen, 27
	IMPORT		strncmp, 29
	IMPORT		strncpy, 30
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		DelayThread, 33
	IMPORT		SetAlarm, 35
	IMPORT		USec2SysClock, 39
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		DeleteSema, 5
	IMPORT		SignalSema, 6
	IMPORT		iSignalSema, 7
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	modload, 0x0103
	IMPORT		SetCheckKelfPathCallback, 13
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT_END

	IMPORT_START	secrman, 0x0103
	IMPORT		SecrSetMcCommandHandler, 4
	IMPORT		SecrSetMcDevIDHandler, 5
	IMPORT		SecrAuthCard, 6
	IMPORT_END

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdRC, 51
	IMPORT_END
