/* The IOP library functions FILEIO calls. */

	.include "imports.inc"

	.set	noreorder
	.set	noat
	.text

	IMPORT_START	sysmem, 0x0101
	IMPORT		AllocSysMemory, 4
	IMPORT		FreeSysMemory, 5
	IMPORT		Kprintf, 14
	IMPORT_END

	IMPORT_START	loadcore, 0x0103
	IMPORT		FlushDcache, 5
	IMPORT		QueryBootMode, 12
	IMPORT_END

	IMPORT_START	intrman, 0x0102
	IMPORT		CpuEnableIntr, 9
	IMPORT		CpuSuspendIntr, 17
	IMPORT		CpuResumeIntr, 18
	IMPORT_END

	IMPORT_START	sifman, 0x0101
	IMPORT		sceSifInit, 5
	IMPORT		sceSifSetDma, 7
	IMPORT		sceSifDmaStat, 8
	IMPORT		sceSifCheckInit, 29
	IMPORT_END

	IMPORT_START	thbase, 0x0101
	IMPORT		CreateThread, 4
	IMPORT		DeleteThread, 5
	IMPORT		StartThread, 6
	IMPORT		ExitThread, 8
	IMPORT		GetThreadId, 20
	IMPORT		ReferThreadStatus, 22
	IMPORT		DelayThread, 33
	IMPORT_END

	IMPORT_START	thevent, 0x0101
	IMPORT		CreateEventFlag, 4
	IMPORT		SetEventFlag, 6
	IMPORT		ClearEventFlag, 8
	IMPORT		WaitEventFlag, 10
	IMPORT_END

	IMPORT_START	thmsgbx, 0x0101
	IMPORT		CreateMbx, 4
	IMPORT		DeleteMbx, 5
	IMPORT		SendMbx, 6
	IMPORT		ReceiveMbx, 8
	IMPORT_END

	IMPORT_START	sifcmd, 0x0101
	IMPORT		sceSifSendCmd, 12
	IMPORT		sceSifInitRpc, 14
	IMPORT		sceSifRegisterRpc, 17
	IMPORT		sceSifSetRpcQueue, 19
	IMPORT		sceSifRpcLoop, 22
	IMPORT		sceSifGetOtherData, 23
	IMPORT_END

	IMPORT_START	stdio, 0x0103
	IMPORT		printf, 4
	IMPORT_END

	IMPORT_START	ioman, 0x0104
	IMPORT		open, 4
	IMPORT		close, 5
	IMPORT		read, 6
	IMPORT		write, 7
	IMPORT		lseek, 8
	IMPORT		ioctl, 9
	IMPORT		remove, 10
	IMPORT		mkdir, 11
	IMPORT		rmdir, 12
	IMPORT		dopen, 13
	IMPORT		dclose, 14
	IMPORT		dread, 15
	IMPORT		getstat, 16
	IMPORT		chstat, 17
	IMPORT		format, 18
	IMPORT		AddDrv, 20
	IMPORT		DelDrv, 21
	IMPORT		rename, 25
	IMPORT		chdir, 26
	IMPORT		sync, 27
	IMPORT		mount, 28
	IMPORT		umount, 29
	IMPORT		lseek64, 30
	IMPORT		devctl, 31
	IMPORT		symlink, 32
	IMPORT		readlink, 33
	IMPORT		ioctl2, 34
	IMPORT_END

	IMPORT_START	sysclib, 0x0103
	IMPORT		memcpy, 12
	IMPORT_END
