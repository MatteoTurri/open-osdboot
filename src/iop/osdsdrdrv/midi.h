/* osdsdrdrv: MIDI server commands and bank transfer requests. */

#ifndef SDR_MIDI_H
#define SDR_MIDI_H

#include <types.h>

#define SEQUENCE_MODE 0
#define SONG_MODE 1

typedef struct {
	u_char *header;
	u_char *data;
	u_int size;
	u_char *destination;
	char path[0];
} BankTransfer;

int load_sequence(void *sequence, int mode, int song);
int transfer_bank_file(BankTransfer *bank);
int transfer_bank(BankTransfer *bank);
int load_bank(int index, BankTransfer *bank);
void set_voice_priority(int index, int priority);
void set_midi_volume(int index, int volume);
int init_midi(int size);
int shutdown_midi(int arg);
int stop_midi(int arg);
int midi_status(void);
int seek_midi(int position);
int play_midi(int arg);
void *midi_command(u_int command, void *data, int size);

#endif
