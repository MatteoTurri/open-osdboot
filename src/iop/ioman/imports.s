/* The IOP library functions IOMAN calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		SetRebootTimeLibraryHandlingMode, 27
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		look_ctype_table, 8
	IMPORT		bzero, 17
	IMPORT		strcmp, 22
	IMPORT		index, 25
	IMPORT		strlen, 27
	IMPORT		strncpy, 30
	IMPORT		strtol, 36
	IMPORT_END
