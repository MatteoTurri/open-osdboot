/* The library MODLOAD exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	modload, 0x0105
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		ReBootStart
	EXPORT		LoadModuleAddress
	EXPORT		LoadModule
	EXPORT		LoadStartModule
	EXPORT		StartModule
	EXPORT		LoadModuleBufferAddress
	EXPORT		LoadModuleBuffer
	EXPORT		LoadStartKelfModule
	EXPORT		SetSecrmanCallbacks
	EXPORT		SetCheckKelfPathCallback
	EXPORT		GetLoadfileCallbacks
	EXPORT		IsIllegalBootDevice
	EXPORT		GetModuleIdList
	EXPORT		ReferModuleStatus
	EXPORT		GetModuleIdListByName
	EXPORT		LoadModuleWithOption
	EXPORT		StopModule
	EXPORT		UnloadModule
	EXPORT		SearchModuleByName
	EXPORT		SearchModuleByAddress
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		SelfStopModule
	EXPORT		SelfUnloadModule
	EXPORT		AllocLoadMemory
	EXPORT		FreeLoadMemory
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
