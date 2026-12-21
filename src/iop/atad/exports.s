/* The library ATAD exports, used by the HDD and PFS file systems. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	atad, 0x0102
	EXPORT		start
	EXPORT		_retonly
	EXPORT		shutdown
	EXPORT		_retonly
	EXPORT		sceAtaInit
	EXPORT		sceAtaSoftReset
	EXPORT		sceAtaExecCmd
	EXPORT		sceAtaWaitResult
	EXPORT		sceAtaGetError
	EXPORT		sceAtaDmaTransfer
	EXPORT		sceAtaSecuritySetPassword
	EXPORT		sceAtaSecurityUnLock
	EXPORT		sceAtaSecurityEraseUnit
	EXPORT		sceAtaIdle
	EXPORT		sceAtaGetSceId
	EXPORT		sceAtaSmartReturnStatus
	EXPORT		sceAtaSmartSaveAttr
	EXPORT		sceAtaFlushCache
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
