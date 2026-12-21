/* The IOP library functions SIFCMD calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	loadcore, 0x0103
	IMPORT		RegisterLibraryEntries, 6
	IMPORT		QueryBootMode, 12
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		ReleaseIntrHandler, 5
	IMPORT		EnableIntr, 6
	IMPORT		DisableIntr, 7
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sifman_shutdown, 2
	IMPORT		sceSifInit, 5
	IMPORT		sceSifSetDChain, 6
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifSetMSFlag, 22
	IMPORT		sceSifSetSMFlag, 24
	IMPORT		sceSifSetSubAddr, 27
	IMPORT		sceSifCheckInit, 29
	IMPORT		sceSifSetDmaIntr, 32
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		SleepThread, 24
	IMPORT		iWakeupThread, 26
	IMPORT		GetSystemStatusFlag, 41
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		iSetEventFlag, 7
	IMPORT		ClearEventFlag, 8
	IMPORT		WaitEventFlag, 10
	IMPORT_END
