/* The IOP library functions MCSERV calls. */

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

	IMPORT_START	sysclib, 0x0102
	IMPORT		memcpy, 12
	IMPORT		strncmp, 29
	IMPORT		strtol, 36
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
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
	IMPORT		sceSifGetOtherData, 23
	IMPORT		sceSifRemoveRpc, 24
	IMPORT		sceSifRemoveRpcQueue, 25
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		TerminateThread, 10
	IMPORT		ChangeThreadPriority, 14
	IMPORT		GetThreadId, 20
	IMPORT		ReferThreadStatus, 22
	IMPORT		DelayThread, 33
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	mcman, 0x0206
	IMPORT		McOpen, 6
	IMPORT		McClose, 7
	IMPORT		McRead, 8
	IMPORT		McWrite, 9
	IMPORT		McSeek, 10
	IMPORT		McFormat, 11
	IMPORT		McGetDir, 12
	IMPORT		McDelete, 13
	IMPORT		McFlush, 14
	IMPORT		McChDir, 15
	IMPORT		McSetFileInfo, 16
	IMPORT		McDetectCard2, 21
	IMPORT		McGetFormat, 22
	IMPORT		McGetEntSpace, 23
	IMPORT		McReplaceBadBlock, 24
	IMPORT		McGetSlotMax, 26
	IMPORT		McUnformat, 36
	IMPORT		McRetOnly, 37
	IMPORT		McGetFreeClusters, 38
	IMPORT		McGetMcType, 39
	IMPORT		McGetModuleInfo, 42
	IMPORT		McCheckBlock, 45
	IMPORT		McGetIoSema, 53
	IMPORT_END
