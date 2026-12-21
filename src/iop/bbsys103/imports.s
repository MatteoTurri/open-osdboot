/* The libraries BBSYS103 imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	cdvdman, 0x0101
	IMPORT		sceCdInit, 4
	IMPORT		sceCdGetDiskType, 12
	IMPORT		sceCdDiskReady, 13
	IMPORT		sceCdReadClock, 24
	IMPORT		sceCdMmode, 75
	IMPORT		sceCdReadDiskID, 79
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		open, 4
	IMPORT		close, 5
	IMPORT		read, 6
	IMPORT		lseek, 8
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcmp, 11
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		strlen, 27
	IMPORT		strncpy, 30
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		TerminateThread, 10
	IMPORT		DelayThread, 33
	IMPORT		GetSystemTime, 34
	IMPORT_END
