/* The IOP library functions PADMAN calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0102
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sio2man, 0x0203
	IMPORT		sio2_stat70_get, 11
	IMPORT		sio2_pad_transfer_init, 23
	IMPORT		sio2_transfer, 25
	IMPORT		sio2_transfer_reset, 52
	IMPORT		sio2_mtap_change_slot, 57
	IMPORT		sio2_mtap_get_slot_max, 58
	IMPORT		sio2_mtap_update_slots, 60
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		ExitThread, 8
	IMPORT		GetThreadId, 20
	IMPORT		ReferThreadStatus, 22
	IMPORT		iReferThreadStatus, 23
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		DeleteEventFlag, 5
	IMPORT		SetEventFlag, 6
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifInit, 5
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifDmaStat, 8
	IMPORT		sceSifCheckInit, 29
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT_END

	IMPORT_START	vblank, 0x0101
	IMPORT		RegisterVblankHandler, 8
	IMPORT		ReleaseVblankHandler, 9
	IMPORT_END

	IMPORT_START	sysclib, 0x0102
	IMPORT		look_ctype_table, 8
	IMPORT		strncmp, 29
	IMPORT		strtol, 36
	IMPORT_END
