/* The library STDIO exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	stdio, 0x0103
	EXPORT		start
	EXPORT		stdio_init
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		printf
	EXPORT		getchar
	EXPORT		putchar
	EXPORT		puts
	EXPORT		gets
	EXPORT		fdprintf
	EXPORT		fdgetc
	EXPORT		fdputc
	EXPORT		fdputs
	EXPORT		fdgets
	EXPORT		vfdprintf
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
