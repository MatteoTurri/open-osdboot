/*
 * The stand-in for the library stdio that SYSCLIB registers, every entry a
 * function that does nothing, until STDIO registers the real one.
 */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	stdio, 0x0103
	EXPORT		stdio_stub		/* start */
	EXPORT		stdio_stub		/* stdio_init */
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		stdio_stub		/* printf */
	EXPORT		stdio_stub		/* getchar */
	EXPORT		stdio_stub		/* putchar */
	EXPORT		stdio_stub		/* puts */
	EXPORT		stdio_stub		/* gets */
	EXPORT		stdio_stub		/* fdprintf */
	EXPORT		stdio_stub		/* fdgetc */
	EXPORT		stdio_stub		/* fdputc */
	EXPORT		stdio_stub		/* fdputs */
	EXPORT		stdio_stub		/* fdgets */
	EXPORT		stdio_stub		/* vfdprintf */
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
