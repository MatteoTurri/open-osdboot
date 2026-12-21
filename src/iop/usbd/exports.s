/* The library USBD exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	usbd, 0x0101
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceUsbdRegisterLdd
	EXPORT		sceUsbdUnregisterLdd
	EXPORT		sceUsbdScanStaticDescriptor
	EXPORT		sceUsbdSetPrivateData
	EXPORT		sceUsbdGetPrivateData
	EXPORT		sceUsbdOpenPipe
	EXPORT		sceUsbdClosePipe
	EXPORT		sceUsbdTransferPipe
	EXPORT		sceUsbdOpenPipeAligned
	EXPORT		sceUsbdGetDeviceLocation
	EXPORT		sceUsbdRegisterAutoloader
	EXPORT		sceUsbdUnregisterAutoloader
	EXPORT		sceUsbdChangeThreadPriority
	EXPORT		sceUsbdGetReportDescriptor
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
