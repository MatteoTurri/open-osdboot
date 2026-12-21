/*
 * SYSCLIB: the C library of the IOP, as a library of the other modules, and a
 * stand-in for the library of STDIO until STDIO itself is loaded.
 */

#include <kernel.h>

ModuleInfo Module = { "System_C_lib", 0x0202 };

static char __ps2_libinfo__[16] = "PsIIsysclib 2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_sysclib;
extern struct _iop_library _exp_stdio;

int sysclib_init(void);

int start(int argc, char *argv[])
{
	return sysclib_init();
}

/*
 * Registers sysclib, then the stand-in for stdio, one version below the one
 * of its table so that the real STDIO, of that version, can take its place.
 */
int sysclib_init(void)
{
	_exp_stdio.version--;
	if (RegisterLibraryEntries(&_exp_sysclib) == 0 && RegisterLibraryEntries(&_exp_stdio) == 0) {
		return RESIDENT_END;
	}
	return NO_RESIDENT_END;
}
