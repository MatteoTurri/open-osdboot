/* The IOP library functions HDD calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcmp, 11
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		strchr, 21
	IMPORT		strcmp, 22
	IMPORT		strcpy, 23
	IMPORT		strlen, 27
	IMPORT		strncmp, 29
	IMPORT		strncpy, 30
	IMPORT		strrchr, 32
	IMPORT		strtol, 36
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		DeleteSema, 5
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuDisableIntr, 8
	IMPORT		CpuEnableIntr, 9
	IMPORT_END

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT_END

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdRI, 22
	IMPORT		sceCdReadClock, 24
	IMPORT_END

	IMPORT_START	dev9, 0x0103
	IMPORT		Dev9CardStop, 6
	.if	OSDBOOT_DEBUG
	IMPORT		Dev9Log, 9
	.endif
	IMPORT_END

	IMPORT_START	atad, 0x0102
	IMPORT		sceAtaInit, 4
	IMPORT		sceAtaDmaTransfer, 9
	IMPORT		sceAtaSecurityUnLock, 11
	IMPORT		sceAtaIdle, 13
	IMPORT		sceAtaGetSceId, 14
	IMPORT		sceAtaSmartReturnStatus, 15
	IMPORT		sceAtaSmartSaveAttr, 16
	IMPORT		sceAtaFlushCache, 17
	IMPORT_END
