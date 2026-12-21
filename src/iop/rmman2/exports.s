/* The library RMMAN2 exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	rmman2, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		rmmanInit
	EXPORT		rmmanOpen
	EXPORT		rmmanClose
	EXPORT		rmmanEnd
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
