/* The IOP library functions ATAD calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT		putchar, 6
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memset, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		DelayThread, 33
	IMPORT		SetAlarm, 35
	IMPORT		CancelAlarm, 37
	IMPORT		USec2SysClock, 39
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	dev9, 0x0103
	IMPORT		SpdRegisterIntrHandler, 4
	IMPORT		SpdDmaTransfer, 5
	IMPORT		SpdIntrEnable, 7
	IMPORT		SpdIntrDisable, 8
	.if	OSDBOOT_DEBUG
	IMPORT		Dev9Log, 9
	.endif
	IMPORT_END
