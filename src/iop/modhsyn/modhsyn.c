/* modhsyn: Registration of the SPU2 synthesizer library. */

#include <kernel.h>

ModuleInfo Module = { "SPU2_Synthesizer_Module", 0x0105 };
extern struct _iop_library _exp_modhsyn;

int start(int argc, char **argv)
{
	int state, result;

	CpuSuspendIntr(&state);
	result = RegisterLibraryEntries(&_exp_modhsyn);
	CpuResumeIntr(state);
	return result ? NO_RESIDENT_END : RESIDENT_END;
}
