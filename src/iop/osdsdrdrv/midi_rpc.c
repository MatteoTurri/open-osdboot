/* osdsdrdrv: MIDI commands sent by the EE. */

#include <stdio.h>
#include "driver.h"
#include "midi.h"

#define MIDI_COMMAND_MASK (SDR_MIDI | SDR_OPCODE_MASK)

void *midi_command(u_int command, void *data, int size)
{
	static int result = 0; /* NOTE: bug: the EE requests 16 bytes from a four-byte reply. */
	int index, mode;

	result = 0;
	index = command & SDR_TARGET_MASK;
	switch (command & MIDI_COMMAND_MASK) {
	case SDR_MIDI_START:
		result = play_midi(*(int *)data);
		break;
	case SDR_MIDI_INIT:
		result = init_midi(*(int *)data);
		break;
	case SDR_MIDI_SETSQ:
		mode = ((int *)data)[1];
		if (mode != SEQUENCE_MODE && mode != SONG_MODE)
			mode = SEQUENCE_MODE;
		result = load_sequence(*(void **)data, mode, ((int *)data)[2]);
		break;
	case SDR_MIDI_SETHD:
		result = load_bank(index, data);
		break;
	case SDR_MIDI_STOP:
		result = stop_midi(*(int *)data);
		break;
	case SDR_MIDI_SEEK:
		result = seek_midi(*(int *)data);
		break;
	case SDR_MIDI_TRANSBD:
		result = transfer_bank(data);
		break;
	case SDR_MIDI_TRANSBDPACKET:
		result = transfer_bank_file(data);
		break;
	case SDR_MIDI_GETSTATUS:
		result = midi_status();
		break;
	case SDR_MIDI_SETATTR:
		set_voice_priority(index, *(int *)data);
		break;
	case SDR_MIDI_SETVOL:
		set_midi_volume(index, *(int *)data);
		break;
	case SDR_MIDI_EXIT:
		result = shutdown_midi(*(int *)data);
		break;
	case SDR_MIDI_SENDSQSTREAM:
		break;
	default:
		printf("SCEOSD_MIDI driver error: unknown command %x \n", command);
		break;
	}
	return &result;
}
