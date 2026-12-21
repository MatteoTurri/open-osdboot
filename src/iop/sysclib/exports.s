/* The library sysclib, which SYSCLIB exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	sysclib, 0x0103
	EXPORT		start
	EXPORT		sysclib_init
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		setjmp
	EXPORT		longjmp
	EXPORT		_toupper
	EXPORT		_tolower
	EXPORT		look_ctype_table
	EXPORT		get_ctype_table
	EXPORT		memchr
	EXPORT		memcmp
	EXPORT		memcpy
	EXPORT		memmove
	EXPORT		memset
	EXPORT		bcmp
	EXPORT		bcopy
	EXPORT		bzero
	EXPORT		prnt
	EXPORT		sprintf
	EXPORT		strcat
	EXPORT		strchr
	EXPORT		strcmp
	EXPORT		strcpy
	EXPORT		strcspn
	EXPORT		index
	EXPORT		rindex
	EXPORT		strlen
	EXPORT		strncat
	EXPORT		strncmp
	EXPORT		strncpy
	EXPORT		strpbrk
	EXPORT		strrchr
	EXPORT		strspn
	EXPORT		strstr
	EXPORT		strtok
	EXPORT		strtol
	EXPORT		atob
	EXPORT		strtoul
	EXPORT		_retonly
	EXPORT		_wmemcopy
	EXPORT		_wmemset
	EXPORT		vsprintf
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
