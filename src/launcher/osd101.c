/*
 * LoadExecPS2 for OSDSYS 1.01. Appends the launcher's arguments to the
 * program's own, skipping the path in OSD_ARGV[0].
 */

#include "launcher.h"

/* the arguments OSDSYS 1.01 was started with */
#define OSD_ARGC        (*(int *)0x28d800)
#define OSD_ARGV        ((char **)0x28d804)

void osd101_loadexec(char *filename, int argc, char *argv[])
{
	register int sysno __asm__("$3");
	register char *arg_file __asm__("$4");
	register int arg_argc __asm__("$5");
	register char **arg_argv __asm__("$6");
	int i, n, count;

	for (i = 0, n = 0; i < argc; i++, n++) {
		loadexec_args[n] = argv[i];
	}
	count = OSD_ARGC;
	for (i = 1, n = argc; i < count && n < LOADEXEC_MAXARGS; i++, n++) {
		loadexec_args[n] = OSD_ARGV[i];
	}

	/* the system call itself: the launcher's stubs are gone by now */
	__asm__ volatile("li %0, %1" : "=r"(sysno) : "i"(SYS_LOADEXECPS2));
	__asm__ volatile("move %0, %1" : "=r"(arg_file) : "r"(filename));
	__asm__ volatile("move %0, %1" : "=r"(arg_argc) : "r"(n));
	__asm__ volatile("move %0, %1" : "=r"(arg_argv) : "r"(loadexec_args));
	__asm__ volatile("syscall" : : "r"(sysno), "r"(arg_file), "r"(arg_argc), "r"(arg_argv));
}
