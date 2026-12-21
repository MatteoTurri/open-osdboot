/* The libraries PFS imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		look_ctype_table, 8
	IMPORT		memcmp, 11
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		sprintf, 19
	IMPORT		strchr, 21
	IMPORT		strcmp, 22
	IMPORT		strcpy, 23
	IMPORT		strlen, 27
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
	IMPORT		FreeSysMemory, 5
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		open, 4
	IMPORT		close, 5
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT		ioctl2, 34
	IMPORT_END

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdReadClock, 24
	IMPORT_END
