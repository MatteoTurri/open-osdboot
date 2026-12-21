/* The library PADMAN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	padman, 0x0203
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		padInit
	EXPORT		padEnd
	EXPORT		padPortOpen
	EXPORT		padPortClose
	EXPORT		padSetupEEButtonData
	EXPORT		padGetModeConfig
	EXPORT		padInfoAct
	EXPORT		padInfoComb
	EXPORT		padInfoMode
	EXPORT		padSetMainMode
	EXPORT		padSetActDirect
	EXPORT		padSetActAlign
	EXPORT		padGetButtonMask
	EXPORT		padSetButtonInfo
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
