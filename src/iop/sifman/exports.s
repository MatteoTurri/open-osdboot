/* The library sifman, which SIFMAN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	sifman, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		shutdown
	EXPORT		_retonly
	EXPORT		sceSifDma2Init
	EXPORT		sceSifInit
	EXPORT		sceSifSetDChain
	EXPORT		sceSifSetDma
	EXPORT		sceSifDmaStat
	EXPORT		sceSifSetOneDma
	EXPORT		sceSifSendSync
	EXPORT		sceSifIsSending
	EXPORT		sceSifDma0Transfer
	EXPORT		sceSifDma0Sync
	EXPORT		sceSifDma0Sending
	EXPORT		sceSifDma1Transfer
	EXPORT		sceSifDma1Sync
	EXPORT		sceSifDma1Sending
	EXPORT		sceSifDma2Transfer
	EXPORT		sceSifDma2Sync
	EXPORT		sceSifDma2Sending
	EXPORT		sceSifGetMSFlag
	EXPORT		sceSifSetMSFlag
	EXPORT		sceSifGetSMFlag
	EXPORT		sceSifSetSMFlag
	EXPORT		sceSifGetMainAddr
	EXPORT		sceSifGetSubAddr
	EXPORT		sceSifSetSubAddr
	EXPORT		sceSifIntrMain
	EXPORT		sceSifCheckInit
	EXPORT		sceSifSetDmaIntrHandler
	EXPORT		sceSifResetDmaIntrHandler
	EXPORT		sceSifSetDmaIntr
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
