/* The IOP library functions MODLOAD calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT		QueryMemSize, 6
	IMPORT		QueryBlockTopAddress, 9
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		GetLoadcoreInternalData, 3
	IMPORT		FlushIcache, 4
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		LinkLibraryEntries, 8
	IMPORT		UnLinkLibraryEntries, 9
	IMPORT		QueryBootMode, 12
	IMPORT		RegisterModule, 16
	IMPORT		ReleaseModule, 17
	IMPORT		AddRebootNotifyHandler, 20
	IMPORT		SetCacheCtrl, 21
	IMPORT		ProbeExecutableObject, 22
	IMPORT		LoadExecutableObject, 23
	IMPORT		SearchModuleCBByAddr, 24
	IMPORT		ApplyElfRelSection, 25
	IMPORT		CopyModInfo, 26
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		strcmp, 22
	IMPORT		strcpy, 23
	IMPORT		strlen, 27
	IMPORT		strncpy, 30
	IMPORT		_wmemset, 41
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		open, 4
	IMPORT		close, 5
	IMPORT		read, 6
	IMPORT		lseek, 8
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT		QueryIntrContext, 23
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		TerminateThread, 10
	IMPORT		ChangeThreadPriority, 14
	IMPORT		GetThreadId, 20
	IMPORT		CheckThreadStack, 21
	IMPORT		SleepThread, 24
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		SetEventFlag, 6
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END
