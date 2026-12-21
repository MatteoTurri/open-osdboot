/*
 * libkernl: the system call stubs, one for each entry of the kernel's table
 * in its order, the reserved ones included. A negative number is the entry
 * for interrupt handlers.
 */

	.set	noat
	.set	noreorder

	.macro	SYSCALL_STUB name, number
	.globl	\name
	.ent	\name
\name:
	addiu	$3, $0, \number
	syscall
	jr	$31
	nop
	.end	\name
	.endm

	.text
	.align	4
	SYSCALL_STUB	RFU000_FullReset, 0
	SYSCALL_STUB	ResetEE, 1
	SYSCALL_STUB	SetGsCrt, 2
	SYSCALL_STUB	RFU003, 3
	SYSCALL_STUB	Exit, 4
	SYSCALL_STUB	RFU005, 5
	SYSCALL_STUB	LoadExecPS2, 6
	SYSCALL_STUB	ExecPS2, 7
	SYSCALL_STUB	RFU008, 8
	SYSCALL_STUB	RFU009, 9
	SYSCALL_STUB	AddSbusIntcHandler, 10
	SYSCALL_STUB	RemoveSbusIntcHandler, 11
	SYSCALL_STUB	Interrupt2Iop, 12
	SYSCALL_STUB	SetVTLBRefillHandler, 13
	SYSCALL_STUB	SetVCommonHandler, 14
	SYSCALL_STUB	SetVInterruptHandler, 15
	SYSCALL_STUB	AddIntcHandler, 16
	SYSCALL_STUB	AddIntcHandler2, 16
	SYSCALL_STUB	RemoveIntcHandler, 17
	SYSCALL_STUB	AddDmacHandler, 18
	SYSCALL_STUB	AddDmacHandler2, 18
	SYSCALL_STUB	RemoveDmacHandler, 19
	SYSCALL_STUB	_EnableIntc, 20
	SYSCALL_STUB	_DisableIntc, 21
	SYSCALL_STUB	_EnableDmac, 22
	SYSCALL_STUB	_DisableDmac, 23
	SYSCALL_STUB	SetAlarm, 252
	SYSCALL_STUB	ReleaseAlarm, 253
	SYSCALL_STUB	_iEnableIntc, -26
	SYSCALL_STUB	_iDisableIntc, -27
	SYSCALL_STUB	_iEnableDmac, -28
	SYSCALL_STUB	_iDisableDmac, -29
	SYSCALL_STUB	iSetAlarm, -254
	SYSCALL_STUB	iReleaseAlarm, -255
	SYSCALL_STUB	CreateThread, 32
	SYSCALL_STUB	DeleteThread, 33
	SYSCALL_STUB	StartThread, 34
	SYSCALL_STUB	ExitThread, 35
	SYSCALL_STUB	ExitDeleteThread, 36
	SYSCALL_STUB	TerminateThread, 37
	SYSCALL_STUB	iTerminateThread, -38
	SYSCALL_STUB	DisableDispatchThread, 39
	SYSCALL_STUB	EnableDispatchThread, 40
	SYSCALL_STUB	ChangeThreadPriority, 41
	SYSCALL_STUB	iChangeThreadPriority, -42
	SYSCALL_STUB	RotateThreadReadyQueue, 43
	SYSCALL_STUB	_iRotateThreadReadyQueue, -44
	SYSCALL_STUB	ReleaseWaitThread, 45
	SYSCALL_STUB	iReleaseWaitThread, -46
	SYSCALL_STUB	GetThreadId, 47
	SYSCALL_STUB	ReferThreadStatus, 48
	SYSCALL_STUB	iReferThreadStatus, -49
	SYSCALL_STUB	SleepThread, 50
	SYSCALL_STUB	WakeupThread, 51
	SYSCALL_STUB	_iWakeupThread, -52
	SYSCALL_STUB	CancelWakeupThread, 53
	SYSCALL_STUB	iCancelWakeupThread, -54
	SYSCALL_STUB	SuspendThread, 55
	SYSCALL_STUB	_iSuspendThread, -56
	SYSCALL_STUB	ResumeThread, 57
	SYSCALL_STUB	iResumeThread, -58
	SYSCALL_STUB	JoinThread, 59
	SYSCALL_STUB	RFU060, 60
	SYSCALL_STUB	RFU061, 61
	SYSCALL_STUB	EndOfHeap, 62
	SYSCALL_STUB	RFU063, 63
	SYSCALL_STUB	CreateSema, 64
	SYSCALL_STUB	DeleteSema, 65
	SYSCALL_STUB	SignalSema, 66
	SYSCALL_STUB	iSignalSema, -67
	SYSCALL_STUB	WaitSema, 68
	SYSCALL_STUB	PollSema, 69
	SYSCALL_STUB	iPollSema, -70
	SYSCALL_STUB	ReferSemaStatus, 71
	SYSCALL_STUB	iReferSemaStatus, -72
	SYSCALL_STUB	RFU073, 73
	SYSCALL_STUB	SetOsdConfigParam, 74
	SYSCALL_STUB	GetOsdConfigParam, 75
	SYSCALL_STUB	GetGsHParam, 76
	SYSCALL_STUB	GetGsVParam, 77
	SYSCALL_STUB	SetGsHParam, 78
	SYSCALL_STUB	SetGsVParam, 79
	SYSCALL_STUB	RFU080_CreateEventFlag, 80
	SYSCALL_STUB	RFU081_DeleteEventFlag, 81
	SYSCALL_STUB	RFU082_SetEventFlag, 82
	SYSCALL_STUB	RFU083_iSetEventFlag, -83
	SYSCALL_STUB	RFU084_ClearEventFlag, 84
	SYSCALL_STUB	RFU085_iClearEventFlag, -85
	SYSCALL_STUB	RFU086_WaitEvnetFlag, 86
	SYSCALL_STUB	RFU087_PollEvnetFlag, 87
	SYSCALL_STUB	RFU088_iPollEvnetFlag, -88
	SYSCALL_STUB	RFU089_ReferEventFlagStatus, 89
	SYSCALL_STUB	RFU090_iReferEventFlagStatus, -90
	SYSCALL_STUB	RFU091, 91
	SYSCALL_STUB	EnableIntcHandler, 92
	SYSCALL_STUB	iEnableIntcHandler, -92
	SYSCALL_STUB	DisableIntcHandler, 93
	SYSCALL_STUB	iDisableIntcHandler, -93
	SYSCALL_STUB	EnableDmacHandler, 94
	SYSCALL_STUB	iEnableDmacHandler, -94
	SYSCALL_STUB	DisableDmacHandler, 95
	SYSCALL_STUB	iDisableDmacHandler, -95
	SYSCALL_STUB	KSeg0, 96
	SYSCALL_STUB	EnableCache, 97
	SYSCALL_STUB	DisableCache, 98
	SYSCALL_STUB	GetCop0, 99
	SYSCALL_STUB	FlushCache, 100
	SYSCALL_STUB	CpuConfig, 102
	SYSCALL_STUB	iGetCop0, -103
	SYSCALL_STUB	iFlushCache, -104
	SYSCALL_STUB	iCpuConfig, -106
	SYSCALL_STUB	sceSifStopDma, 107
	SYSCALL_STUB	SetCPUTimerHandler, 108
	SYSCALL_STUB	SetCPUTimer, 109
	SYSCALL_STUB	SetOsdConfigParam2, 110
	SYSCALL_STUB	GetOsdConfigParam2, 111
	SYSCALL_STUB	GsGetIMR, 112
	SYSCALL_STUB	iGsGetIMR, -112
	SYSCALL_STUB	GsPutIMR, 113
	SYSCALL_STUB	iGsPutIMR, -113
	SYSCALL_STUB	SetPgifHandler, 114
	SYSCALL_STUB	SetVSyncFlag, 115
	SYSCALL_STUB	RFU116, 116
	SYSCALL_STUB	_print, 117
	SYSCALL_STUB	sceSifDmaStat, 118
	SYSCALL_STUB	isceSifDmaStat, -118
	SYSCALL_STUB	sceSifSetDma, 119
	SYSCALL_STUB	isceSifSetDma, -119
	SYSCALL_STUB	sceSifSetDChain, 120
	SYSCALL_STUB	isceSifSetDChain, -120
	SYSCALL_STUB	sceSifSetReg, 121
	SYSCALL_STUB	sceSifGetReg, 122
	SYSCALL_STUB	ExecOSD, 123
	SYSCALL_STUB	Deci2Call, 124
	SYSCALL_STUB	PSMode, 125
	SYSCALL_STUB	MachineType, 126
	SYSCALL_STUB	GetMemorySize, 127

/* the version of the library: the file and load services check its number */
	.data
	.globl	__ps2_klibinfo__
__ps2_klibinfo__:
	.ascii	"PsIIlibkernl2340"
