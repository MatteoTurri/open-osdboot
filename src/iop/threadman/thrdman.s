/*
 * The library thrdman: only its name and version, which modules built for
 * this kernel import to require it; it has no functions.
 */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	thrdman, 0x0102
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
