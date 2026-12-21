/* modhsyn: Synthesizer state shared by input ports, channels and SPU2 voices. */

#ifndef MODHSYN_INTERNAL_H
#define MODHSYN_INTERNAL_H

#include <cslmidi.h>
#include <midi_common.h>
#include <modhsyn.h>
#include "hd.h"

#define HSYN_BANKS (sceHSynMaxBank + 1)
#define HSYN_CORES sceHSyn_NumCore
#define VOICES_PER_CORE sceHSyn_NumVoice
#define HSYN_VOICES (HSYN_CORES * VOICES_PER_CORE)
#define HSYN_LISTS 3

typedef struct Voice Voice;

typedef struct {
	const sceHardSynthHeaderChunk *header;
	const sceHardSynthProgramChunk *programs;
	const sceHardSynthSampleSetChunk *sets;
	const sceHardSynthSampleChunk *samples;
	const sceHardSynthVagInfoChunk *vags;
	const sceHardSynthSeTimbreChunk *setb;
	u_char *body;
} SoundBank;

typedef struct {
	Voice *next, *prev;
} VoiceList;

typedef struct {
	VoiceList active, sustained, released;
	const sceHardSynthProgramParam *program;
	sceHSynEnv *env;
	SoundBank *bank;
	u_short portamento_time;
	short pitch_bend;
	short next_bend;            /* for the next note only */
	u_char bank_index, volume, expression, breath, modulation;
	u_char next_expression;     /* for the next note only, from sceCslMidiHsStatusEx1 */
	char next_pan, pan;
	u_char sustain, portamento, portamento_note, nrpn, parameter, value;
} Channel;

/* The synthesizer's own part of a port, in sceHSynEnv.system. */
typedef struct {
	u_short volume;
	u_char voice_count;
	u_char reserved; /* unused, but part of the layout */
	Channel channels[MIDI_CHANNELS];
	SoundBank banks[HSYN_BANKS];
} SynthState;

#define SYNTH_STATE(env) ((SynthState *)(env)->system)

#define LFO_CYCLE (1 << 16)

typedef struct Oscillator Oscillator;

struct Oscillator {
	u_char state, on_release;
	u_short delay, remaining;
	int gain, gain_step;
	short sample;
	short (*wave)(Oscillator *osc, int wrapped);
	int phase, increment;
	const short *samples;
	u_short length;
};

typedef struct {
	u_char state;
	short current, start, delta;
	int step;
	u_int duration, elapsed;
} Ramp;

typedef struct {
	int left, right;
} StereoGain;

typedef struct {
	int state, direction, current, start, target, step;
	u_int duration, repeats, reverse, elapsed, tail;
	StereoGain gain;
	int in_phase;
} PanRamp;

/* Voices are linked independently by SPU core and by MIDI channel.
   Each circular list is its own end marker at the relevant link offset. */
struct Voice {
	VoiceList core_link, channel_link;
	u_short flags, level, priority, base_volume, volume, pan_left, pan_right;
	short pan, pitch_depth[2], base_pitch_depth[2], detune;
	u_short glide_step, pitch_override;
	u_short reserved; /* unused, but part of the layout */
	int pitch, bend, glide, rate;
	u_char core, number, bank_index, note;
	u_int id;
	u_char velocity, group, curve, end_delay, gain_left, gain_right, pan_mode;
	char volume_depth[2], base_volume_depth[2];
	char in_phase;
	u_char expression, expression_override;
	char pan_override;
	u_char input_mode, source, wave_type;
	char balance;
	u_char reserved5; /* unused, but part of the layout */
	SynthState *state;
	Channel *channel;
	union {
		const sceHardSynthProgramParam *program;
		const sceHardSynthSeTimbreNoteBlock *timbre;
	} instrument;
	const sceHardSynthSplitBlock *split;
	const sceHardSynthSampleParam *sample;
	const sceHardSynthVagParam *vag;
	u_char *body;
	Oscillator pitch_lfo, volume_lfo;
	Ramp pitch_ramp, volume_ramp;
	PanRamp pan_ramp;
};

#define CHANNEL_END(list) ((Voice *)((u_char *)(list) - sizeof(VoiceList)))

void bend_voice(Voice *voice, short bend);
void update_voice_volume(Voice *voice);
void set_voice_breath(Voice *voice, u_char value);
void set_voice_modulation(Voice *voice, u_char value);
void set_voice_pan(Voice *voice, char pan);
void set_sustain(Channel *channel, u_char value);
void all_notes_off(Channel *channel);
void all_sound_off(Channel *channel);
void reset_controllers(Channel *channel);

void set_effect_type(u_char parameter, u_char value);
void set_effect_parameter(u_char parameter, u_char value);
#define VOICE_KEY_ON 0x200
void prepare_sesq_voice(Voice *voice);
void prepare_voice(Voice *voice);
void start_glide(Voice *voice);
int reap_voices(void);
void stop_group(Channel *channel, u_char group);
int limit_sesq_group(Channel *channel, u_char group, u_char limit);
int steal_channel_voice(SynthState *state, u_short priority);
int steal_sesq_voice(SynthState *state, u_short priority);
Voice *take_sesq_voice(u_char flags);
Voice *steal_active(u_short priority, u_char flags);
Voice *steal_pending(u_short priority, u_char flags);
Voice *steal_sesq_active(u_short priority, u_char flags);
Voice *steal_sesq_pending(u_short priority, u_char flags);
Voice *choose_sesq_voice(u_short priority, u_char flags, int filter, int sesq_only);

void note_on(sceHSynEnv *env, Channel *channel, u_int index, u_char note, u_char velocity, u_int id);
void note_off(Channel *channel, u_char note, u_int id);

void handle_message(sceHSynEnv *env, u_int index, u_char status, u_char first, u_char second);
void set_note_pan(Channel *channel, u_char note, u_int id, u_char value);
void set_note_expression(Channel *channel, u_char note, u_int id, u_char value);
void set_note_bend(Channel *channel, u_char note, u_int id, u_char msb, u_char lsb);
int start_pitch_ramp(Voice *voice, u_int duration, u_short cents, int command);
int start_pan_ramp(Voice *voice, u_int command, u_int duration, u_int repeats, char position, u_int extra);
int start_volume_ramp(Voice *voice, u_int duration, u_char velocity);

enum {
	ROTATE_RIGHT,
	ROTATE_LEFT,
	STOP_ROTATION,
	ROTATE_RIGHT_TO,
	ROTATE_LEFT_TO,
	STOP_AT_POSITION,
	PAN_RIGHT_TO = 12,
	PAN_LEFT_TO
};

void stop_sesq_note(sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_int velocity, u_int id);
void stop_note_id_in_env(sceHSynEnv *env, u_int id);
void stop_matching_notes_in_env(sceHSynEnv *env, u_int index, u_int id, u_int mask);
int play_bank_note(sceHSynEnv *env, u_int index, int source, u_char number, u_char note, u_char velocity, char pan,
    u_short pitch, u_int id);
int play_effect_note(sceHSynEnv *env, u_int index, int source, u_char number, u_char note, u_char velocity, char pan,
    u_short pitch, u_int id);
int sesq_note_on(sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_char velocity, char pan,
    u_short pitch, u_int id);
void process_sesq(sceHSynEnv *env, u_int index, const u_char *cursor, const u_char *end);

extern sceHSyn_VoiceStat *voice_status;
extern u_char synth_sesq_voice_limit;
extern u_char hsyn_force_mono;
extern u_int hsyn_masked_bits[HSYN_CORES];
extern VoiceList hsyn_free_list[HSYN_CORES], synth_reserved_list[HSYN_CORES];
extern u_char hsyn_free_voice_counts[HSYN_CORES];

void prepend_voice(Voice *voice, VoiceList *head);
void append_voice(Voice *voice, VoiceList *head);
void unlink_voice(Voice *voice);
void prepend_channel_voice(Voice *voice, VoiceList *head);
void append_channel_voice(Voice *voice, VoiceList *head);
void unlink_channel_voice(Voice *voice);
void select_program(SynthState *state, Channel *channel, u_char number);
void set_pitch_bend(Channel *channel, u_char msb, u_char lsb);
void set_volume(Channel *channel, u_char value);
void set_expression(Channel *channel, u_char value);
void set_breath(Channel *channel, u_char value);
void set_modulation(Channel *channel, u_char value);
void set_portamento_time(Channel *channel, u_char value);
void set_portamento(Channel *channel, u_char value);
void set_portamento_note(Channel *channel, u_char note);
void set_pan(Channel *channel, u_char value);
void init_channel(Channel *channel, sceHSynEnv *env);
void init_voices(void);
int get_environment(sceCslCtx *context, u_int index, sceHSynEnv **env, SynthState **state);

typedef struct {
	u_int left, right;
} VoiceMix;

extern VoiceMix synth_dry_mix_bits[HSYN_CORES], wet_mix[HSYN_CORES];
extern u_int key_on_voices[HSYN_CORES], key_off[HSYN_CORES], noise_voice_bits[HSYN_CORES];
extern VoiceList hsyn_active_list[HSYN_CORES], hsyn_pending_list[HSYN_CORES];
extern u_char synth_last_voice;
extern int scan_voices;
#define TIME_FRAC_BITS 8     /* tick period in 1/256 ms */
extern u_int tick_period;

int key_on_elapsed(void);
int start_voices(void);
int update_voices(void);
void process_inputs(sceCslBuffCtx *buffers, int count);
void stop_sesq_notes(Channel *channel);
void silence_sesq(Channel *channel);

int velocity_curve(u_char velocity, u_char center, u_char curve, const sceHSynUserVelocityMap *table, int count);
void init_midi_voice(Voice *voice);
void init_sesq_voice(Voice *voice);
int reset_pitch_ramp(Voice *voice);
int reset_volume_ramp(Voice *voice);
int reset_pan_ramp(Voice *voice);

u_char apply_velocity_curve(u_char velocity, u_char curve, const sceHSynUserVelocityMap *table, int count);

#define RAMP_IDLE 0
#define RAMP_ACTIVE 1
#define RAMP_DONE 2
#define PAN_SPAN 255
#define PAN_UNIT 4096
#define PITCH_FALL 15
#define CENTS_PER_SEMITONE 100

short random_sample(void);
short advance_lfo(Oscillator *osc);
void release_lfo(Oscillator *osc);

extern u_char midi_voices, sesq_voices;

#define VOICE_PENDING 8
#define VOICE_SUSTAIN 0x100
#define VOICE_HOLD_MASK 0x300
#define VOICE_STAT_VALID 0x80
#define VOICE_STAT_STATE 0x70
#define FAST_RELEASE 0xc021
#define VOICE_CORE_MASK (SCEHD_SPU_CORE_0 | SCEHD_SPU_CORE_1)

Voice *take_free_voice(u_char flags);
void cancel_pending(Voice *voice);
void free_voice(Voice *voice);

#define GLIDE_UP 2
#define GLIDE_DOWN 4
#define LEVEL_MAX 0x7fff

int advance_pitch_ramp(Ramp *ramp);
int advance_volume_ramp(Voice *voice);
int advance_pan_ramp(Voice *voice);
void update_pitch(Voice *voice);
void write_volume(Voice *voice);

#define SPU_MAX_PARAM 0x3fff
#define LFO_AMPLITUDE 16384
#define PITCH_LFO_MASK (SCEHD_LFO_PITCH_KEYON | SCEHD_LFO_PITCH_KEYOFF | SCEHD_LFO_PITCH_BOTH)
#define VOLUME_LFO_MASK (SCEHD_LFO_AMP_KEYON | SCEHD_LFO_AMP_KEYOFF | SCEHD_LFO_AMP_BOTH)
#define BEND_CENTER 8192
#define PAN_LIMIT 63
#define SEMITONES_PER_OCTAVE 12

void init_lfo(Oscillator *osc, const sceHardSynthProgramParam *program, const sceHSynUserLfoWave *table, int count,
    u_char flags, u_short delay, u_short fade, u_int interval, int volume);
void init_sesq_lfo(Oscillator *osc, const sceHardSynthSeTimbreNoteBlock *timbre, const sceHSynUserLfoWave *table,
    int count, u_char flags, u_short delay, u_short fade, u_int interval, int volume);
short add_pitch_depth(short base, int key, int velocity);
char add_volume_depth(char base, int key, int velocity);
int velocity_depth(Voice *voice, char depth, u_char center, u_char curve);
void calculate_pan(Voice *voice, int offset);
u_int velocity_volume(Voice *voice);
void set_sesq_breath(Voice *voice, u_char value);
void set_sesq_modulation(Voice *voice, u_char value);
void calculate_sesq_pan(Voice *voice);

extern u_char key_core;
extern u_int key_seconds, synth_last_key_on_usec;
u_short attack_decay(int note, const sceHardSynthSampleParam *sample);
u_short sustain_release(int note, const sceHardSynthSampleParam *sample);

#endif
