/* The library CDVDFSV exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	cdvdfsv, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		cdvdfsv_dummyentry
	EXPORT		sceCdChangeThreadPriority
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
