/* The library timrman, which TIMEMANI exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	timrman, 0x0102
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		GetTimersTable
	EXPORT		AllocHardTimer
	EXPORT		ReferHardTimer
	EXPORT		FreeHardTimer
	EXPORT		SetTimerMode
	EXPORT		GetTimerStatus
	EXPORT		SetTimerCounter
	EXPORT		GetTimerCounter
	EXPORT		SetTimerCompare
	EXPORT		GetTimerCompare
	EXPORT		SetHoldMode
	EXPORT		GetHoldMode
	EXPORT		GetHoldReg
	EXPORT		GetHardTimerIntrCode
	EXPORT		GetTimerMode
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		SetTimerHandler
	EXPORT		SetOverflowHandler
	EXPORT		SetupHardTimer
	EXPORT		StartHardTimer
	EXPORT		StopHardTimer
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
