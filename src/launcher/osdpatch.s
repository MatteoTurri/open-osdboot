/*
 * A word holding the launcher's _gp, on the 128-byte boundary before the
 * LoadExecPS2 routines copied into OSDSYS; nothing reads it.
 */

	.text
	.align	7
	.word	_gp
