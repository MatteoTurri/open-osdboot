/* The IOP library functions LOADFILE calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		FlushDcache, 5
	IMPORT		QueryBootMode, 12
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuDisableIntr, 8
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		strcmp, 22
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

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifDmaStat, 8
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT_END

	IMPORT_START	modload, 0x0105
	IMPORT		LoadStartModule, 7
	IMPORT		StartModule, 8
	IMPORT		LoadModuleBuffer, 10
	IMPORT		LoadStartKelfModule, 11
	IMPORT		GetLoadfileCallbacks, 14
	IMPORT		IsIllegalBootDevice, 15
	IMPORT		StopModule, 20
	IMPORT		UnloadModule, 21
	IMPORT		SearchModuleByName, 22
	IMPORT		SearchModuleByAddress, 23
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		StartThread, 6
	IMPORT		GetThreadId, 20
	IMPORT_END
