/* The library LOADCORE exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	loadcore, 0x0103
	EXPORT		start
	EXPORT		loadcore_reinit
	EXPORT		_retonly
	EXPORT		GetLoadcoreInternalData
	EXPORT		FlushIcache
	EXPORT		FlushDcache
	EXPORT		RegisterLibraryEntries
	EXPORT		ReleaseLibraryEntries
	EXPORT		LinkLibraryEntries
	EXPORT		UnLinkLibraryEntries
	EXPORT		RegisterNonAutoLinkEntries
	EXPORT		QueryLibraryEntryTable
	EXPORT		QueryBootMode
	EXPORT		RegisterBootMode
	EXPORT		LockLibraryClient
	EXPORT		UnLockLibraryClient
	EXPORT		RegisterModule
	EXPORT		ReleaseModule
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		AddRebootNotifyHandler
	EXPORT		SetCacheCtrl
	EXPORT		ProbeExecutableObject
	EXPORT		LoadExecutableObject
	EXPORT		SearchModuleCBByAddr
	EXPORT		ApplyElfRelSection
	EXPORT		CopyModInfo
	EXPORT		SetRebootTimeLibraryHandlingMode
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
