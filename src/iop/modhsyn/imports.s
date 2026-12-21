/* The libraries MODHSYN imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	libsd, 0x0104
	IMPORT		sceSdInit, 4
	IMPORT		sceSdSetParam, 5
	IMPORT		sceSdGetParam, 6
	IMPORT		sceSdSetSwitch, 7
	IMPORT		sceSdGetSwitch, 8
	IMPORT		sceSdSetAddr, 9
	IMPORT		sceSdGetAddr, 10
	IMPORT		sceSdSetCoreAttr, 11
	IMPORT		sceSdNote2Pitch, 13
	IMPORT		sceSdPitch2Note, 14
	IMPORT		sceSdProcBatch, 15
	IMPORT		sceSdProcBatchEx, 16
	IMPORT		sceSdVoiceTrans, 17
	IMPORT		sceSdBlockTrans, 18
	IMPORT		sceSdVoiceTransStatus, 19
	IMPORT		sceSdBlockTransStatus, 20
	IMPORT		sceSdSetEffectAttr, 23
	IMPORT		sceSdGetEffectAttr, 24
	IMPORT		sceSdClearEffectWorkArea, 25
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	loadcore, 0x0102
	IMPORT		RegisterLibraryEntries, 6
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		GetSystemTime, 34
	IMPORT		SysClock2USec, 40
	IMPORT_END
