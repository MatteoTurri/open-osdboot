/* The IOP library functions RMMAN calls. */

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

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sio2man, 0x0203
	IMPORT		sio2_rm_transfer_init, 49
	IMPORT		sio2_transfer, 51
	IMPORT		sio2_transfer_reset, 52
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		ExitThread, 8
	IMPORT		GetThreadId, 20
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		DeleteEventFlag, 5
	IMPORT		SetEventFlag, 6
	IMPORT		WaitEventFlag, 10
	IMPORT		ReferEventFlagStatus, 13
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifInit, 5
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifCheckInit, 29
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT_END

	IMPORT_START	vblank, 0x0101
	IMPORT		WaitVblankStart, 4
	IMPORT_END
