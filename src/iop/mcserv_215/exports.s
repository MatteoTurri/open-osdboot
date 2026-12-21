/* The library MCSERV exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	mcserv, 0x0201
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		McServChangeThreadPriority
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
