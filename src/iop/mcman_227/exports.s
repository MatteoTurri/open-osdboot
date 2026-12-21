/* The library MCMAN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	mcman, 0x0206
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		McDetectCard
	EXPORT		McOpen
	EXPORT		McClose
	EXPORT		McRead
	EXPORT		McWrite
	EXPORT		McSeek
	EXPORT		McFormat
	EXPORT		McGetDir
	EXPORT		McDelete
	EXPORT		McFlush
	EXPORT		McChDir
	EXPORT		McSetFileInfo
	EXPORT		McEraseBlock
	EXPORT		McReadPage
	EXPORT		McWritePage
	EXPORT		McDataChecksum
	EXPORT		McDetectCard2
	EXPORT		McGetFormat
	EXPORT		McGetEntSpace
	EXPORT		McReplaceBadBlock
	EXPORT		McCloseAll
	EXPORT		McGetSlotMax
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		McReadPS1PDACard
	EXPORT		McWritePS1PDACard
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		McUnformat
	EXPORT		McRetOnly
	EXPORT		McGetFreeClusters
	EXPORT		McGetMcType
	EXPORT		McSetPS1CardFlag
	EXPORT		_retonly
	EXPORT		McGetModuleInfo
	EXPORT		McGetCardSpec
	EXPORT		McGetFATentry
	EXPORT		McCheckBlock
	EXPORT		McSetFATentry
	EXPORT		McReadDirEntry
	EXPORT		Mc1stCacheEntSetWrFlagOff
	EXPORT		McCreateDirentry
	EXPORT		McReadCluster
	EXPORT		McFlushCache
	EXPORT		McSetDirEntryState
	EXPORT		McGetIoSema
	EXPORT		McTestFastRead
	EXPORT		McGetSio2Version
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
