/* The libraries BBSYS101 imports. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	atad, 0x0101
	IMPORT		sceAtaGetSceId, 14
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT		sceSifRemoveRpc, 24
	IMPORT		sceSifRemoveRpcQueue, 25
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT		memset, 14
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		TerminateThread, 10
	IMPORT		GetThreadId, 20
	IMPORT_END
