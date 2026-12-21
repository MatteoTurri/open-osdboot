/* The libraries OSDSDRDRV imports. */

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
	IMPORT		sceSdGetCoreAttr, 12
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
	IMPORT		sceSdSetTransIntrHandler, 26
	IMPORT		sceSdSetSpu2IntrHandler, 27
	IMPORT_END

	IMPORT_START	modhsyn, 0x0104
	IMPORT		sceHSyn_Init, 4
	IMPORT		sceHSyn_ATick, 5
	IMPORT		sceHSyn_Load, 6
	IMPORT		sceHSyn_VoiceTrans, 7
	IMPORT		sceHSyn_SetReservVoice, 8
	IMPORT		sceHSyn_SetVolume, 10
	IMPORT		sceHSyn_SetVoiceStatBuffer, 15
	IMPORT_END

	IMPORT_START	modmidi, 0x0104
	IMPORT		sceMidi_Init, 4
	IMPORT		sceMidi_ATick, 5
	IMPORT		sceMidi_Load, 6
	IMPORT		sceMidi_SelectSong, 7
	IMPORT		sceMidi_SongPlaySwitch, 8
	IMPORT		sceMidi_SongSetLocation, 13
	IMPORT		sceMidi_SelectMidi, 14
	IMPORT		sceMidi_MidiPlaySwitch, 15
	IMPORT		sceMidi_MidiSetLocation, 16
	IMPORT_END

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		RegisterIntrHandler, 4
	IMPORT		ReleaseIntrHandler, 5
	IMPORT		EnableIntr, 6
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		open, 4
	IMPORT		close, 5
	IMPORT		read, 6
	IMPORT		lseek, 8
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		FlushDcache, 5
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifBindRpc, 15
	IMPORT		sceSifCallRpc, 16
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifInit, 5
	IMPORT		sceSifCheckInit, 29
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		look_ctype_table, 8
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT		strncmp, 29
	IMPORT		strtol, 36
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		ChangeThreadPriority, 14
	IMPORT		GetThreadId, 20
	IMPORT		ReferThreadStatus, 22
	IMPORT		SleepThread, 24
	IMPORT		iWakeupThread, 26
	IMPORT		USec2SysClock, 39
	IMPORT_END

	IMPORT_START	thsemap, 0x0101
	IMPORT		CreateSema, 4
	IMPORT		DeleteSema, 5
	IMPORT		SignalSema, 6
	IMPORT		WaitSema, 8
	IMPORT_END

	IMPORT_START	timrman, 0x0102
	IMPORT		AllocHardTimer, 4
	IMPORT		FreeHardTimer, 6
	IMPORT		SetTimerMode, 7
	IMPORT		GetTimerStatus, 8
	IMPORT		GetTimerCounter, 10
	IMPORT		SetTimerCompare, 11
	IMPORT		GetHardTimerIntrCode, 16
	IMPORT		SetTimerHandler, 20
	IMPORT		SetupHardTimer, 22
	IMPORT		StartHardTimer, 23
	IMPORT		StopHardTimer, 24
	IMPORT_END
