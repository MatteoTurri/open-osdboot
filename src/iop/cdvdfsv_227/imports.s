/* The IOP library functions CDVDFSV calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		FlushDcache, 5
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		ReleaseLibraryEntries, 7
	IMPORT		QueryBootMode, 12
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuEnableIntr, 9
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
	IMPORT		ExitDeleteThread, 9
	IMPORT		TerminateThread, 10
	IMPORT		ChangeThreadPriority, 14
	IMPORT		GetThreadId, 20
	IMPORT		ReferThreadStatus, 22
	IMPORT		DelayThread, 33
	IMPORT		SetAlarm, 35
	IMPORT		iSetAlarm, 36
	IMPORT		CancelAlarm, 37
	IMPORT		iCancelAlarm, 38
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		ClearEventFlag, 8
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifSendCmd, 12
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT		sceSifRemoveRpc, 24
	IMPORT		sceSifRemoveRpcQueue, 25
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifInit, 5
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifDmaStat, 8
	IMPORT		sceSifCheckInit, 29
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		strncmp, 29
	IMPORT		strtol, 36
	IMPORT_END

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdInit, 4
	IMPORT		sceCdStandby, 5
	IMPORT		sceCdRead, 6
	IMPORT		sceCdSeek, 7
	IMPORT		sceCdGetError, 8
	IMPORT		sceCdGetToc, 9
	IMPORT		sceCdSearchFile, 10
	IMPORT		sceCdSync, 11
	IMPORT		sceCdGetDiskType, 12
	IMPORT		sceCdTrayReq, 14
	IMPORT		sceCdStop, 15
	IMPORT		sceCdPosToInt, 16
	IMPORT		sceCdCheckCmd, 21
	IMPORT		sceCdRI, 22
	IMPORT		sceCdReadClock, 24
	IMPORT		sceCdStatus, 28
	IMPORT		sceCdApplySCmd, 29
	IMPORT		sceCdOpenConfig, 31
	IMPORT		sceCdCloseConfig, 32
	IMPORT		sceCdReadConfig, 33
	IMPORT		sceCdWriteConfig, 34
	IMPORT		sceCdPause, 38
	IMPORT		sceCdBreak, 39
	IMPORT		sceCdGetReadPos, 44
	IMPORT		sceCdNop, 46
	IMPORT		sceGetFsvRbuf, 47
	IMPORT		sceCdstm1Cb, 49
	IMPORT		sceCdSC, 50
	IMPORT		sceCdApplyNCmd, 54
	IMPORT		sceCdRead0, 62
	IMPORT		sceCdRV, 63
	IMPORT		sceCdRM, 64
	IMPORT		sceCdPowerOff, 74
	IMPORT		sceCdMmode, 75
	IMPORT		sceCdReadGUID, 80
	IMPORT		sceCdSetTimeout, 81
	IMPORT		sceCdReadModelID, 82
	IMPORT_END
