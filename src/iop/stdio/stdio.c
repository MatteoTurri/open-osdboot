/* STDIO: the console input and output of the IOP, as a library of the other modules. */

#include <kernel.h>

ModuleInfo Module = { "Stdio", 0x0202 };

static char __ps2_libinfo__[16] = "PsIIstdio   2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_stdio;

int stdio_init(void);

int start(int argc, char *argv[])
{
	return stdio_init();
}

/* Registers the library: RESIDENT_END, or NO_RESIDENT_END if it fails. */
int stdio_init(void)
{
	return RegisterLibraryEntries(&_exp_stdio) != 0;
}
