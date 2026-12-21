/* The libraries THREADMAN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	thbase, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		GetThreadCtx
	EXPORT		CreateThread
	EXPORT		DeleteThread
	EXPORT		StartThread
	EXPORT		StartThreadArgs
	EXPORT		ExitThread
	EXPORT		ExitDeleteThread
	EXPORT		TerminateThread
	EXPORT		iTerminateThread
	EXPORT		DisableDispatchThread
	EXPORT		EnableDispatchThread
	EXPORT		ChangeThreadPriority
	EXPORT		iChangeThreadPriority
	EXPORT		RotateThreadReadyQueue
	EXPORT		iRotateThreadReadyQueue
	EXPORT		ReleaseWaitThread
	EXPORT		iReleaseWaitThread
	EXPORT		GetThreadId
	EXPORT		CheckThreadStack
	EXPORT		ReferThreadStatus
	EXPORT		iReferThreadStatus
	EXPORT		SleepThread
	EXPORT		WakeupThread
	EXPORT		iWakeupThread
	EXPORT		CancelWakeupThread
	EXPORT		iCancelWakeupThread
	EXPORT		SuspendThread
	EXPORT		iSuspendThread
	EXPORT		ResumeThread
	EXPORT		iResumeThread
	EXPORT		DelayThread
	EXPORT		GetSystemTime
	EXPORT		SetAlarm
	EXPORT		iSetAlarm
	EXPORT		CancelAlarm
	EXPORT		iCancelAlarm
	EXPORT		USec2SysClock
	EXPORT		SysClock2USec
	EXPORT		GetSystemStatusFlag
	EXPORT_END
	.word	0			/* unused, but part of the layout */

	EXPORT_START	thevent, 0x0101
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		CreateEventFlag
	EXPORT		DeleteEventFlag
	EXPORT		SetEventFlag
	EXPORT		iSetEventFlag
	EXPORT		ClearEventFlag
	EXPORT		iClearEventFlag
	EXPORT		WaitEventFlag
	EXPORT		PollEventFlag
	EXPORT		_retonly
	EXPORT		ReferEventFlagStatus
	EXPORT		iReferEventFlagStatus
	EXPORT_END
	.word	0			/* unused, but part of the layout */

	EXPORT_START	thsemap, 0x0101
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		CreateSema
	EXPORT		DeleteSema
	EXPORT		SignalSema
	EXPORT		iSignalSema
	EXPORT		WaitSema
	EXPORT		PollSema
	EXPORT		_retonly
	EXPORT		ReferSemaStatus
	EXPORT		iReferSemaStatus
	EXPORT_END
	.word	0			/* unused, but part of the layout */

	EXPORT_START	thmsgbx, 0x0101
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		CreateMbx
	EXPORT		DeleteMbx
	EXPORT		SendMbx
	EXPORT		iSendMbx
	EXPORT		ReceiveMbx
	EXPORT		PollMbx
	EXPORT		_retonly
	EXPORT		ReferMbxStatus
	EXPORT		iReferMbxStatus
	EXPORT_END
	.word	0			/* unused, but part of the layout */

	EXPORT_START	thfpool, 0x0101
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		CreateFpl
	EXPORT		DeleteFpl
	EXPORT		AllocateFpl
	EXPORT		pAllocateFpl
	EXPORT		ipAllocateFpl
	EXPORT		FreeFpl
	EXPORT		_retonly
	EXPORT		ReferFplStatus
	EXPORT		iReferFplStatus
	EXPORT_END
	.word	0			/* unused, but part of the layout */

	EXPORT_START	thvpool, 0x0101
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		CreateVpl
	EXPORT		DeleteVpl
	EXPORT		AllocateVpl
	EXPORT		pAllocateVpl
	EXPORT		ipAllocateVpl
	EXPORT		FreeVpl
	EXPORT		_retonly
	EXPORT		ReferVplStatus
	EXPORT		iReferVplStatus
	EXPORT_END
	.word	0			/* unused, but part of the layout */

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
