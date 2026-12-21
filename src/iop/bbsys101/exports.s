/* The library BBSYS101 exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	bbsys101, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

_retonly:
	jr	$31
	nop
