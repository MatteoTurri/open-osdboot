/* modmidi: Sequence playback state and the interface between the song and track players. */

#ifndef MODMIDI_INTERNAL_H
#define MODMIDI_INTERNAL_H

#include <cslmidi.h>
#include <midi_common.h>
#include <modmidi.h>
#include "sq.h"

#define MIDI_LOOPS 8
#define SONG_REPEATS 8
#define MIDI_PITCH_UNSET 0xffff

#define MIDI_PITCH_HIGH_BITS 0x8080
#define MIDI_CONTINUE 0x80
#define MIDI_FIRST_TWO_BYTES 0xffff
#define MIDI_MESSAGE_MASK 0x7f7fff
#define MIDI_BROADCAST_MASK 0xfffff0

/* Controller 32 selects the output port of a channel. */
#define CC_OUTPUT_PORT 32

#define USEC_PER_MINUTE 60000000U
#define MIDI_DEFAULT_TEMPO 120
#define SONG_MIN_TEMPO 10

#define SONG_STATUS_MASK (sceMidiSongStat_inPlay | sceMidiSongStat_waitMidi | sceMidiSongStat_dataEnd)

/* SongPlayback.seek_flags */
#define SEEK_DELAYED 1
#define SEEK_WITH_PRE_COMMANDS 2
#define SEEK_SEARCHING 4

#define SONG_COMMAND 0xa0
#define SONG_OFFSET 0xa1
#define SONG_TRACK 0
#define SONG_VOLUME 1
#define SONG_VOLUME_UP 2
#define SONG_VOLUME_DOWN 3
#define SONG_PAN 4
#define SONG_PAN_RIGHT 5
#define SONG_PAN_LEFT 6
#define SONG_FADE_TIME 7
#define SONG_FADE_TO 8
#define SONG_REPEAT 0x11
#define SONG_TEMPO 0x21
#define SONG_FASTER 0x22
#define SONG_SLOWER 0x23
#define SONG_CONTROL 0x7f
#define SONG_SILENCE 0
#define SONG_STOP_TRACK 1
#define SONG_END 0x7f

#define CONTROL_MESSAGE(cc, value) (MIDI_CONTROL | ((cc) << 8) | ((value) << 16))

typedef struct {
	u_char id, count, status, skip_delta;
	u_int tick;
	u_char *cursor;
} MidiLoop;

/* Controller values to restore after seeking through a track. */
typedef struct {
	u_char program, bank, modulation, breath, portamento_time;
	u_char volume, pan, expression, sustain, portamento;
	u_short pitch_bend;
} ChannelState;

typedef struct {
	const u_char *cursor;
	u_char remaining;
} SongRepeat;

typedef struct {
	const u_char *start, *cursor;
	int fade_length, fade_remaining;
	u_char target_volume, volume, scale, last_volume, seek_flags, seek_index, pan, tempo;
	u_short tempo_scale;
	SongRepeat repeats[SONG_REPEATS];
} SongPlayback;

/* The sequencer's own part of a port, in sceMidiEnv.system. */
typedef struct {
	const sceSeqHeaderChunk *sequence;
	const sceSeqMidiChunk *midi;
	const sceSeqSongChunk *song;
	const sceSeqMidiCompBlock *messages;
	u_char *start, *cursor;
	u_int tick, elapsed;
	u_int tick_period, ticks_per_quarter, usec_per_quarter, tempo_scale;
	u_char status, skip_delta, volume, nrpn, loop_id;
	u_char reserved; /* unused, but part of the layout */
	u_short channel_mask;
	u_char channel_volume[MIDI_CHANNELS], channel_scale[MIDI_CHANNELS];
	ChannelState channels[MIDI_CHANNELS];
	SongPlayback song_state;
	MidiLoop loops[MIDI_LOOPS];
} Playback;

#define PLAYBACK(env) ((Playback *)(env)->system)

extern int midi_debug, midi_verbose;
extern u_int midi_interval;
extern u_short channel_bits[MIDI_CHANNELS];

int get_environment(sceCslCtx *context, u_int index, sceMidiEnv **env, Playback **playback);
void silence_track(sceMidiEnv *env, sceCslBuffGrp *outputs);
void play_track(sceMidiEnv *env, sceCslBuffGrp *outputs);
void play_song(sceCslCtx *context, int index, sceMidiEnv *env);
u_int read_delta(Playback *playback);
void update_tick_period(Playback *playback);
int rewind_track(sceMidiEnv *env);
int process_events(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs);
void send_message(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs, u_int message, u_int size);
u_int channel_volume(Playback *playback, u_char channel);
void send_volume(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs, u_int channel);
void broadcast(sceCslCtx *context, u_int index, u_int message, u_int size);
void update_song_volume(sceCslCtx *context, u_int index, Playback *playback);
int search_song(sceMidiEnv *env, Playback *playback, u_int position, int include_commands);

#endif
