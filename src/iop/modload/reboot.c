/*
 * MODLOAD: the reboot of the IOP. The resident libraries are terminated, then
 * the boot ROM's IOPBOOT starts the IOP again, from kernel mode.
 */

#include <kernel.h>
#include <iopregs.h>
#include <sysmem.h>
#include <modload.h>
#include <romdir.h>
#include <iopboot.h>
#include "mlpriv.h"

/* what the boot ROM keeps for a reset of the IOP */
struct rom_reset_info {
	u_int unused_00[2];         /* unused, but part of the layout */
	u_int *ssbus_ps1;           /* the SSBUS registers to set: address, value, ..., 0 */
	u_int *ssbus_iop2;
	u_int cache_ps1;            /* the value of the cache control register */
	u_int cache_iop2;
};

#define ROM_RESET_INFO      ((struct rom_reset_info *)(BOOT_ROM_START + 0x2000))

/* where IOPBOOT finds the command line of the next boot */
#define REBOOT_COMMAND      ((char *)0x480)

/* the priority of the thread that reboots */
#define REBOOT_PRIO         7

/* the system call that runs a function in kernel mode, with the interrupts off */
#define SYSCALL_KMODE       12

typedef void (*IopBootEntry)(u_int memsize, u_int mode, char *command, u_int unused);

static void reboot_strcpy(char *dst, const char *src)
{
	while ((*dst++ = *src++) != '\0')
		;
}

/*
 * Calls the third entry of the libraries a reboot terminates: before the
 * interrupts are off (mode LIB_REBOOT_EI) those of any mode but LIB_REBOOT_DI,
 * then (mode LIB_REBOOT_DI) those of any mode but LIB_REBOOT_EI.
 */
static void TerminateResidentLibraries(const char *message, u_int flags, int mode)
{
	struct _iop_library *lib, *next;
	void **entry;
	int libmode;

	if (flags & REBOOT_VERBOSE)
		Kprintf(message);
	for (lib = GetLoadcoreInternalData()->let_next; lib != NULL; lib = next) {
		next = lib->next;
		libmode = lib->flags & LIB_REBOOTMODE;
		if (mode == LIB_REBOOT_EI) {
			if (libmode == LIB_REBOOT_DI)
				continue;
		} else if (libmode == LIB_REBOOT_EI) {
			continue;
		}
		/* the third entry ends the library; a table shorter than three is left alone */
		entry = lib->entry;
		if (entry[0] != NULL && entry[1] != NULL && entry[2] != NULL) {
			if (flags & REBOOT_VERBOSE)
				Kprintf("  %.8s %x \n", lib->name, entry[2]);
			((int (*)(int))entry[2])(0);
		}
	}
}

/* With the interrupts off: sets the SSBUS and the cache as the boot ROM has them, and calls IOPBOOT. */
static void TerminateResidentEntriesDI(const char *command, u_int flags)
{
	struct rom_reset_info *info = ROM_RESET_INFO;
	u_int name[ROM_NAME_BUF / sizeof(u_int)];
	u_int *p;
	IopBootEntry iopboot;
	int prid;

	TerminateResidentLibraries(" ReBootStart:di: Terminate resident Libraries\n", flags, LIB_REBOOT_DI);
	__asm__ volatile("mfc0 %0, $15\n\tnop" : "=r"(prid));     /* PRId */
	if (!(flags & REBOOT_KEEP_SSBUS)) {
		if (prid < PRID_IOP2 || (*IOP_SBUS_CTRL & SBUS_CTRL_PS1_MODE))
			p = info->ssbus_ps1;
		else
			p = info->ssbus_iop2;
		for (; p[0] != 0; p += 2)
			*(u_int *)p[0] = p[1];
	}
	if (!(flags & REBOOT_KEEP_CACHE)) {
		if (prid < PRID_IOP2 || (*IOP_SBUS_CTRL & SBUS_CTRL_PS1_MODE))
			SetCacheCtrl(info->cache_ps1);
		else
			SetCacheCtrl(info->cache_iop2);
	}
	name[2] = 0;
	name[1] = 0;
	name[0] = 0;
	reboot_strcpy((char *)name, "IOPBOOT");
	iopboot = SearchRomFile((void *)BOOT_ROM_START, (void *)BOOT_ROM_SCAN_LIMIT, name);
	if (command[0] == '\0') {
		iopboot(MEM_SIZE_MB(), RESET_SOFT, NULL, 0);
	} else {
		reboot_strcpy(REBOOT_COMMAND, command);
		iopboot(MEM_SIZE_MB(), (flags & REBOOT_UPDATER_MASK) | RESET_UPDATE, REBOOT_COMMAND, 0);
	}
}

/* Calls func(command, flags) in kernel mode, with the interrupts off. */
static int invoke_kmode(void (*func)(const char *, u_int), const char *command, u_int flags)
{
	__asm__("li $2, %0\n\tsyscall" : : "i"(SYSCALL_KMODE));
}

int ReBootStart(const char *command, u_int flags)
{
	ChangeThreadPriority(TH_SELF, REBOOT_PRIO);
	TerminateResidentLibraries(" ReBootStart:ei: Terminate resident Libraries\n", flags, LIB_REBOOT_EI);
	return invoke_kmode(TerminateResidentEntriesDI, command, flags);
}
