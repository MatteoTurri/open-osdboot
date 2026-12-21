/* The library ROMDRV exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	romdrv, 0x0201
	EXPORT		romdrv_init
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		romAddDevice
	EXPORT		romDelDevice
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
