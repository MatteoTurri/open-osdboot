/* The library libsd, which LIBSD exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	libsd, 0x0104
	EXPORT		start
	EXPORT		_retonly
	EXPORT		sceSdQuit
	EXPORT		_retonly
	EXPORT		sceSdInit
	EXPORT		sceSdSetParam
	EXPORT		sceSdGetParam
	EXPORT		sceSdSetSwitch
	EXPORT		sceSdGetSwitch
	EXPORT		sceSdSetAddr
	EXPORT		sceSdGetAddr
	EXPORT		sceSdSetCoreAttr
	EXPORT		sceSdGetCoreAttr
	EXPORT		sceSdNote2Pitch
	EXPORT		sceSdPitch2Note
	EXPORT		sceSdProcBatch
	EXPORT		sceSdProcBatchEx
	EXPORT		sceSdVoiceTrans
	EXPORT		sceSdBlockTrans
	EXPORT		sceSdVoiceTransStatus
	EXPORT		sceSdBlockTransStatus
	EXPORT		sceSdSetTransCallback
	EXPORT		sceSdSetIRQCallback
	EXPORT		sceSdSetEffectAttr
	EXPORT		sceSdGetEffectAttr
	EXPORT		sceSdClearEffectWorkArea
	EXPORT		sceSdSetTransIntrHandler
	EXPORT		sceSdSetSpu2IntrHandler
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
