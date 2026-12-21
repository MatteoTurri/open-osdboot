/* The library CDVDMAN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	cdvdman, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		cdvdman_termcall
	EXPORT		_retonly
	EXPORT		sceCdInit
	EXPORT		sceCdStandby
	EXPORT		sceCdRead
	EXPORT		sceCdSeek
	EXPORT		sceCdGetError
	EXPORT		sceCdGetToc
	EXPORT		sceCdSearchFile
	EXPORT		sceCdSync
	EXPORT		sceCdGetDiskType
	EXPORT		sceCdDiskReady
	EXPORT		sceCdTrayReq
	EXPORT		sceCdStop
	EXPORT		sceCdPosToInt
	EXPORT		sceCdIntToPos
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceCdCheckCmd
	EXPORT		sceCdRI
	EXPORT		_retonly
	EXPORT		sceCdReadClock
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceCdStatus
	EXPORT		sceCdApplySCmd
	EXPORT		_retonly
	EXPORT		sceCdOpenConfig
	EXPORT		sceCdCloseConfig
	EXPORT		sceCdReadConfig
	EXPORT		sceCdWriteConfig
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceCdCallback
	EXPORT		sceCdPause
	EXPORT		sceCdBreak
	EXPORT		_retonly
	EXPORT		sceCdReadConsoleID
	EXPORT		_retonly
	EXPORT		sceCdMV
	EXPORT		sceCdGetReadPos
	EXPORT		_retonly
	EXPORT		sceCdNop
	EXPORT		sceGetFsvRbuf
	EXPORT		sceCdstm0Cb
	EXPORT		sceCdstm1Cb
	EXPORT		sceCdSC
	EXPORT		sceCdRC
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceCdApplyNCmd
	EXPORT		_retonly
	EXPORT		sceCdStInit
	EXPORT		sceCdStRead
	EXPORT		sceCdStSeek
	EXPORT		sceCdStStart
	EXPORT		sceCdStStat
	EXPORT		sceCdStStop
	EXPORT		sceCdRead0
	EXPORT		sceCdRV
	EXPORT		sceCdRM
	EXPORT		_retonly
	EXPORT		sceCdReadChain
	EXPORT		sceCdStPause
	EXPORT		sceCdStResume
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceCdPowerOff
	EXPORT		sceCdMmode
	EXPORT		_retonly
	EXPORT		sceCdStSeekF
	EXPORT		sceCdPOffCallback
	EXPORT		_retonly
	EXPORT		sceCdReadGUID
	EXPORT		sceCdSetTimeout
	EXPORT		sceCdReadModelID
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
