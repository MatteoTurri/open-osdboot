/* modmidi: Sequencer registration and diagnostic options. */

#include <kernel.h>
#include <ctype.h>
#include <sysclib.h>

ModuleInfo Module = { "Midi_Sequencer_Module", 0x0104 };
extern struct _iop_library _exp_modmidi;

int midi_debug = 0;
int midi_verbose = 0;

typedef struct {
	const char *name;
	int length;
	int *value;
} MidiOption;

static MidiOption options[] = { { "debug", 5, &midi_debug }, { "verbose", 7, &midi_verbose }, { NULL, 0, NULL } };

int start(int argc, char **argv)
{
	int i, j, state, result;

	for (i = 1; i < argc; i++) {
		char *arg = argv[i];

		if (strlen(arg)) {
			while (isspace(*arg))
				arg++;
			for (j = 0; options[j].length > 0; j++) {
				if (!strncmp(arg, options[j].name, options[j].length)) {
					*options[j].value = strtol(arg + (options[j].length + 1), NULL, 10);
					break;
				}
			}
		}
	}
	CpuSuspendIntr(&state);
	result = RegisterLibraryEntries(&_exp_modmidi);
	CpuResumeIntr(state);
	return result ? NO_RESIDENT_END : RESIDENT_END;
}
