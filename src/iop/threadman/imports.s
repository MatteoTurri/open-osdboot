/* The IOP library functions THREADMAN calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT		QueryBlockTopAddress, 9
	IMPORT		QueryBlockSize, 10
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		EnableIntr, 6
	IMPORT		CpuDisableIntr, 8
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuInvokeInKmode, 14
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT		QueryIntrContext, 23
	IMPORT		SetNewCtxCb, 28
	IMPORT		SetShouldPreemptCb, 30
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT_END

	IMPORT_START	timrman, 0x0102
	IMPORT		AllocHardTimer, 4
	IMPORT		SetTimerMode, 7
	IMPORT		GetTimerStatus, 8
	IMPORT		SetTimerCounter, 9
	IMPORT		GetTimerCounter, 10
	IMPORT		SetTimerCompare, 11
	IMPORT		GetHardTimerIntrCode, 16
	IMPORT_END

	IMPORT_START	heaplib, 0x0101
	IMPORT		CreateHeap, 4
	IMPORT		DeleteHeap, 5
	IMPORT		AllocHeapMemory, 6
	IMPORT		FreeHeapMemory, 7
	IMPORT		HeapTotalFreeSize, 8
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		RegisterNonAutoLinkEntries, 10
	IMPORT		QueryBootMode, 12
	IMPORT		AddRebootNotifyHandler, 20
	IMPORT		SearchModuleCBByAddr, 24
	IMPORT_END
