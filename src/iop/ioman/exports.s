/* The library IOMAN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	ioman, 0x0104
	EXPORT		start
	EXPORT		_retonly
	EXPORT		shutdown
	EXPORT		_retonly
	EXPORT		open
	EXPORT		close
	EXPORT		read
	EXPORT		write
	EXPORT		lseek
	EXPORT		ioctl
	EXPORT		remove
	EXPORT		mkdir
	EXPORT		rmdir
	EXPORT		dopen
	EXPORT		close			/* dclose */
	EXPORT		dread
	EXPORT		getstat
	EXPORT		chstat
	EXPORT		format
	EXPORT		_retonly
	EXPORT		AddDrv
	EXPORT		DelDrv
	EXPORT		GetDevType
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		rename
	EXPORT		chdir
	EXPORT		sync
	EXPORT		mount
	EXPORT		umount
	EXPORT		lseek64
	EXPORT		devctl
	EXPORT		symlink
	EXPORT		readlink
	EXPORT		ioctl2
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
