/* The library CDVDSTM exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	cdvdstm, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		cdvdstm_termcall
	EXPORT		_retonly
	EXPORT		cdvdstm_dummyentry
	EXPORT_END

_retonly:
	jr	$31
	nop
