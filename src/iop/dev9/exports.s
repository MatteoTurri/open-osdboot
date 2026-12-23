/* The library DEV9 exports, used by ATAD and the network drivers. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	dev9, 0x0103
	EXPORT		start
	EXPORT		_retonly
	EXPORT		shutdown
	EXPORT		_retonly
	EXPORT		SpdRegisterIntrHandler
	EXPORT		SpdDmaTransfer
	EXPORT		Dev9CardStop
	EXPORT		SpdIntrEnable
	EXPORT		SpdIntrDisable
	.if	OSDBOOT_DEBUG
	EXPORT		Dev9Log
	.endif
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
