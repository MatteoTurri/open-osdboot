/* The IOP library functions CDVDFSV calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		ReleaseLibraryEntries, 7
	IMPORT		QueryLibraryEntryTable, 11
	IMPORT		QueryBootMode, 12
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		DisableIntr, 7
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	dmacman, 0x0102
	IMPORT		dmac_ch_set_madr, 4
	IMPORT		dmac_ch_set_bcr, 6
	IMPORT		dmac_ch_set_chcr, 8
	IMPORT		dmac_ch_get_chcr, 9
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
	IMPORT		CancelAlarm, 37
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		iSetEventFlag, 7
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

	IMPORT_START	ioman, 0x0104
	IMPORT		devctl, 31
	IMPORT_END

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdInit, 4
	IMPORT		sceCdStandby, 5
	IMPORT		sceCdSeek, 7
	IMPORT		sceCdGetError, 8
	IMPORT		sceCdGetToc, 9
	IMPORT		sceCdSearchFile, 10
	IMPORT		sceCdSync, 11
	IMPORT		sceCdGetDiskType, 12
	IMPORT		sceCdTrayReq, 14
	IMPORT		sceCdStop, 15
	IMPORT		sceCdPosToInt, 16
	IMPORT		sceCdReadClock, 24
	IMPORT		sceCdWriteClock, 25
	IMPORT		sceCdStatus, 28
	IMPORT		sceCdApplySCmd, 29
	IMPORT		sceCdOpenConfig, 31
	IMPORT		sceCdCloseConfig, 32
	IMPORT		sceCdReadConfig, 33
	IMPORT		sceCdWriteConfig, 34
	IMPORT		sceCdPause, 38
	IMPORT		sceCdBreak, 39
	IMPORT		sceCdReadCDDA, 40
	IMPORT		sceCdGetReadPos, 44
	IMPORT		sceCdCtrlADout, 45
	IMPORT		sceCdNop, 46
	IMPORT		sceGetFsvRbuf, 47
	IMPORT		sceCdstm1Cb, 49
	IMPORT		sceCdSC, 50
	IMPORT		sceCdReadSUBQ, 53
	IMPORT		sceCdApplyNCmd, 54
	IMPORT		sceCdAutoAdjustCtrl, 55
	IMPORT		sceCdRead0, 62
	IMPORT		sceCdRV, 63
	IMPORT		sceCdCancelPOffRdy, 73
	IMPORT		sceCdPowerOff, 74
	IMPORT		sceCdMmode, 75
	IMPORT		sceCdReadFull, 76
	IMPORT		sceCdReadDiskID, 79
	IMPORT		sceCdSetTimeout, 81
	IMPORT		sceCdReadDvdDualInfo, 83
	IMPORT		sceCdLayerSearchFile, 84
	IMPORT		sceCdReadWakeUpTime, 109
	IMPORT		sceCdWriteWakeUpTime, 110
	IMPORT		sceCdRE, 114
	IMPORT		sceCdRcBypassCtl, 115
	IMPORT		sceCdSendSCmd1D, 116
	IMPORT		sceRemote2_7, 117
	IMPORT_END
