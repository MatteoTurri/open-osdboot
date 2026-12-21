/* The library sifcmd, which SIFCMD exports: the SIF commands and the SIF RPC. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	sifcmd, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		shutdown
	EXPORT		_retonly
	EXPORT		sceSifInitCmd
	EXPORT		sceSifExitCmd
	EXPORT		sceSifGetSreg
	EXPORT		sceSifSetSreg
	EXPORT		sceSifSetCmdBuffer
	EXPORT		sceSifSetSysCmdBuffer
	EXPORT		sceSifAddCmdHandler
	EXPORT		sceSifRemoveCmdHandler
	EXPORT		sceSifSendCmd
	EXPORT		isceSifSendCmd
	EXPORT		sceSifInitRpc
	EXPORT		sceSifBindRpc
	EXPORT		sceSifCallRpc
	EXPORT		sceSifRegisterRpc
	EXPORT		sceSifCheckStatRpc
	EXPORT		sceSifSetRpcQueue
	EXPORT		sceSifGetNextRequest
	EXPORT		sceSifExecRequest
	EXPORT		sceSifRpcLoop
	EXPORT		sceSifGetOtherData
	EXPORT		sceSifRemoveRpc
	EXPORT		sceSifRemoveRpcQueue
	EXPORT		sceSifSetSif1CB
	EXPORT		sceSifClearSif1CB
	EXPORT		sceSifSendCmdIntr
	EXPORT		isceSifSendCmdIntr
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
