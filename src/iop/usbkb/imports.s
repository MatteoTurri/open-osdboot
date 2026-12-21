/* The IOP library functions USBKB calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	usbd, 0x0101
	IMPORT		sceUsbdRegisterLdd, 4
	IMPORT		sceUsbdUnregisterLdd, 5
	IMPORT		sceUsbdScanStaticDescriptor, 6
	IMPORT		sceUsbdSetPrivateData, 7
	IMPORT		sceUsbdGetPrivateData, 8
	IMPORT		sceUsbdOpenPipe, 9
	IMPORT		sceUsbdTransferPipe, 11
	IMPORT		sceUsbdGetDeviceLocation, 13
	IMPORT_END

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	sysclib, 0x0102
	IMPORT		strcmp, 22
	IMPORT		strtol, 36
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		StartThread, 6
	IMPORT		GetThreadId, 20
	IMPORT_END
