/* osdsdrdrv: Sequencer for SSsq music and SShd sample banks. Music uses core 1,
 * sound effects use core 0. Both share the sample bank table. */

#include <libsd.h>
#include <midi_common.h>
#include <stdio.h>
#include <sysclib.h>
#include "sound.h"

#define BANK_COUNT 128
#define SEQUENCE_COUNT 24
#define VOICE_COUNT SD_VOICES_PER_CORE
#define ALL_VOICES ((1 << VOICE_COUNT) - 1)
#define ENVELOPE_MAX 0x7fff
#define ADSR2_RELEASE_MASK 0x3f
#define NO_VOICE 0xffff
#define EFFECT_CORE 0
#define SOUND_CORE 1
#define SOUND_DMA 1
#define RAM_SIZE 0x200000
#define SPU_START 0x5010
#define EFFECT_BYTES 0x20000
#define MIX_EFFECT 0x300
#define MIX_ALL 0xfff
#define DEFAULT_SPDIF (SD_SPDIF_COPY_PROHIBIT | SD_SPDIF_MEDIA_DVD)
#define RAW_SPDIF 0x80000000
#define BANK_MAGIC 0x64685353 /* SShd */
#define SEQUENCE_MAGIC 0x71735353 /* SSsq */
#define EVENT_START 0x110
#define MAX_TEMPO 960
#define TICK_SHIFT 12
#define TICKS_PER_UPDATE(seq, rate) (((seq)->resolution * (seq)->tempo * (1 << TICK_SHIFT)) / (rate) / 60)
#define SAMPLE_RATE 44100
#define SEMITONES 12
#define BEND_CENTER 64
#define FINE_CENTER 64
#define PITCH_CENTER 208
#define PITCH_STEPS 16
#define CHANNEL_OFFSET 16
#define CHANNEL_SHIFT 4
#define PITCH_SHIFT 4
#define CC_INCREMENT 96
/* The loop count is the only implemented loop parameter. */
#define LOOP_PARAM_COUNT 0
#define LOOP_PARAM_RESERVED_1 1
#define LOOP_PARAM_RESERVED_2 2
#define LOOP_START 20
#define LOOP_END 30
#define NO_OFFSET 0xffff
#define KEY_DELAY_CYCLES 768
#define WAVE_LENGTH 60
#define WAVE_CYCLE (WAVE_LENGTH * 4)
#define SPLIT_HOLD 1
#define SPLIT_VIBRATO 0x20
#define EFFECT_MIX 0x80
#define SIGNED_FINE(value) ((value) | ((value) & MIDI_HIGH_BIT ? 0xff00 : 0))

/* Word indices in the SShd and SSsq headers. Offsets are in bytes. */
enum {
	BANK_BODY_SIZE = 1,
	HEADER_MAGIC = 3,
	BANK_PROGRAMS = 4,
	BANK_VELOCITY = 5,
	BANK_WAVES = 6,
	BANK_EFFECTS = 11
};

/* The voice attributes of libspu2. The sequencer still fills them before it
 * sets each register through libsd. */
typedef struct {
	short left, right;
} SpuVolume;

typedef struct {
	u_int voice;
	u_int mask;
	SpuVolume volume, volmode, volumex;
	u_short pitch, note, sample_note;
	short envx;
	u_int addr, loop_addr;
	int a_mode, s_mode, r_mode;
	u_short ar, dr, sr, rr, sl, adsr1, adsr2;
} SpuVoiceAttr;

typedef struct {
	u_int volume, count;
	u_int reserved[6]; /* unused, but part of the layout */
} EffectTable;

typedef struct {
	u_short left, right, pitch;
	u_short reserved; /* unused, but part of the layout */
	u_short adsr1, adsr2, flags, mix;
	u_int offset;
	u_int reserved_words[11]; /* unused, but part of the layout */
} Effect;

typedef struct {
	u_char reserved[2]; /* unused, but part of the layout */
	u_char program_number, volume, pan, params[4], modulation, bend, fine, period;
	u_char padding[3]; /* unused, but part of the layout */
} ChannelData;

typedef struct {
	u_char split_count, volume, pan;
	u_char reserved[3]; /* unused, but part of the layout */
	u_char base_note, flags;
} Program;

typedef struct {
	u_char low, high, center, fine;
	u_short offset, adsr1, adsr2;
	u_char sweep, volume, pan, bend_range, wave, flags;
} Split;

typedef struct {
	u_int loaded;
	u_char *header;
	u_int address; /* SPU2 address in units of eight bytes */
} SampleBank;

typedef struct {
	u_short active, note, channel, sequence, releasing, order;
	u_short hold, split_index, wave, phase, vibrato, depth;
	u_short sweep, tuning; /* unused, but part of the layout */
	u_short bank;
	u_short program_volume, velocity, volume, left, right, channel_volume, master;
	short fine;
	u_short bend, bend_range, period, center, sweep_mode, channel_pan, split_pan;
} SoundVoice;

typedef struct {
	u_char status, running_status, first, second;
	int delay, step;
	u_int key_on, key_off, cursor;
	u_char *data;
	u_int start; /* unused, but part of the layout */
	u_int stopped;
	u_short bank, loaded, playing, loop;
	u_short restart;
	u_short loop_status, loop_count, loop_param, loop_mode;
	u_short reserved; /* unused, but part of the layout */
	u_int loop_cursor;
	u_short paused, tempo, resolution;
} Sequence;

typedef struct {
	u_char *header;
	u_int key_on, key_off;
	u_short voices, rate;
} Player;

static u_char *sequence_data;
static u_short *programs;
static u_short *program_offsets; /* unused, but part of the layout */
static u_char *velocity_curve;
static u_short *wave_offsets;
static u_char *wave_data;
static u_int *bank_header;

SoundVoice voices[VOICE_COUNT];
SampleBank sdr_sample_banks[BANK_COUNT];
Sequence sdr_tracks[SEQUENCE_COUNT];
Player sound_player_state;
/* Sixteen pitch steps per semitone at 44.1 kHz. */
/* clang-format off */
static u_short pitch_table[608] = { /* NOTE: bug: entries 64 and 172 dip below the preceding step. */
	1933, 1939, 1947, 1954, 1961, 1969, 1975, 1982, 1989, 1996, 2004, 2011,
	2018, 2026, 2033, 2040, 2048, 2055, 2062, 2070, 2077, 2085, 2092, 2100,
	2108, 2115, 2123, 2130, 2138, 2146, 2154, 2161, 2169, 2177, 2185, 2193,
	2201, 2209, 2217, 2225, 2233, 2241, 2249, 2257, 2265, 2274, 2282, 2290,
	2298, 2307, 2315, 2323, 2332, 2340, 2349, 2357, 2366, 2374, 2383, 2391,
	2400, 2409, 2418, 2426, 2360, 2444, 2453, 2462, 2470, 2479, 2488, 2497,
	2506, 2515, 2525, 2534, 2543, 2552, 2561, 2571, 2580, 2589, 2599, 2608,
	2617, 2627, 2636, 2646, 2655, 2665, 2675, 2684, 2694, 2704, 2714, 2723,
	2733, 2743, 2753, 2763, 2773, 2783, 2793, 2803, 2813, 2824, 2834, 2844,
	2854, 2865, 2875, 2885, 2896, 2906, 2917, 2927, 2938, 2949, 2959, 2970,
	2981, 2992, 3002, 3013, 3024, 3035, 3046, 3057, 3068, 3079, 3090, 3102,
	3113, 3124, 3135, 3147, 3158, 3169, 3181, 3192, 3204, 3216, 3227, 3239,
	3251, 3262, 3274, 3286, 3298, 3310, 3322, 3334, 3346, 3358, 3370, 3382,
	3395, 3407, 3419, 3432, 3444, 3456, 3469, 3481, 3494, 3507, 3519, 3532,
	3545, 3558, 3571, 3584, 3340, 3610, 3623, 3636, 3649, 3662, 3675, 3689,
	3702, 3715, 3729, 3742, 3756, 3769, 3783, 3797, 3810, 3824, 3838, 3852,
	3866, 3880, 3894, 3908, 3922, 3936, 3951, 3965, 3979, 3994, 4008, 4022,
	4037, 4052, 4066, 4081, 4096, 4110, 4125, 4140, 4155, 4170, 4185, 4200,
	4216, 4231, 4246, 4261, 4277, 4292, 4308, 4323, 4339, 4355, 4371, 4386,
	4402, 4418, 4434, 4450, 4466, 4482, 4499, 4515, 4531, 4548, 4564, 4581,
	4597, 4614, 4630, 4647, 4664, 4681, 4698, 4715, 4732, 4749, 4766, 4783,
	4801, 4818, 4835, 4853, 4870, 4888, 4906, 4924, 4941, 4959, 4977, 4995,
	5013, 5031, 5050, 5068, 5086, 5105, 5123, 5142, 5160, 5179, 5198, 5216,
	5235, 5254, 5273, 5292, 5311, 5331, 5350, 5369, 5389, 5408, 5428, 5447,
	5467, 5487, 5507, 5527, 5547, 5567, 5587, 5607, 5627, 5648, 5668, 5688,
	5709, 5730, 5750, 5771, 5792, 5813, 5834, 5855, 5876, 5898, 5919, 5940,
	5962, 5983, 6005, 6027, 6049, 6070, 6092, 6114, 6137, 6159, 6181, 6203,
	6226, 6248, 6271, 6294, 6316, 6339, 6362, 6385, 6408, 6431, 6455, 6478,
	6501, 6525, 6549, 6572, 6596, 6620, 6644, 6668, 6692, 6716, 6741, 6765,
	6789, 6814, 6839, 6863, 6888, 6913, 6938, 6963, 6988, 7014, 7039, 7064,
	7090, 7116, 7141, 7167, 7193, 7219, 7245, 7271, 7298, 7324, 7351, 7377,
	7404, 7431, 7458, 7485, 7512, 7539, 7566, 7593, 7621, 7648, 7676, 7704,
	7732, 7760, 7788, 7816, 7844, 7873, 7901, 7930, 7958, 7987, 8016, 8045,
	8074, 8103, 8133, 8162, 8192, 8221, 8251, 8281, 8311, 8341, 8371, 8401,
	8432, 8462, 8493, 8523, 8554, 8585, 8616, 8647, 8679, 8710, 8742, 8773,
	8805, 8837, 8869, 8901, 8933, 8965, 8998, 9030, 9063, 9096, 9129, 9162,
	9195, 9228, 9261, 9295, 9328, 9362, 9396, 9430, 9464, 9498, 9533, 9567,
	9603, 9637, 9671, 9706, 9742, 9777, 9812, 9848, 9883, 9919, 9955, 9991,
	10027, 10063, 10100, 10136, 10173, 10210, 10247, 10284, 10321, 10358, 10396, 10433,
	10471, 10509, 10547, 10585, 10623, 10662, 10700, 10739, 10778, 10817, 10856, 10895,
	10935, 10974, 11014, 11054, 11094, 11134, 11174, 11214, 11255, 11296, 11337, 11378,
	11419, 11460, 11501, 11543, 11585, 11627, 11669, 11711, 11753, 11796, 11838, 11881,
	11924, 11967, 12011, 12054, 12098, 12141, 12185, 12229, 12274, 12318, 12363, 12407,
	12452, 12497, 12542, 12588, 12633, 12679, 12725, 12771, 12817, 12863, 12910, 12957,
	13004, 13051, 13098, 13145, 13193, 13240, 13288, 13336, 13385, 13433, 13482, 13530,
	13579, 13628, 13678, 13727, 13777, 13827, 13877, 13927, 13977, 14028, 14079, 14129,
	14181, 14232, 14283, 14335, 14387, 14439, 14491, 14543, 14596, 14649, 14702, 14755,
	14808, 14862, 14916, 14970, 15024, 15078, 15133, 15187, 15242, 15297, 15353, 15408,
	15464, 15520, 15576, 15632, 15689, 15746, 15803, 15860, 15917, 15975, 16033, 16091,
	16149, 16207, 16266, 16325, 16384, 16443, 16502, 16562, 16622, 16682, 16742, 16803,
	16864, 16925, 16986, 17047, 17109, 17171, 17233, 17295,
};

static u_char pan_table[32][2] = {
	{ 128,   0 }, { 128,   8 }, { 128,  16 }, { 128,  24 },
	{ 128,  32 }, { 128,  40 }, { 128,  48 }, { 128,  56 },
	{ 128,  64 }, { 128,  72 }, { 128,  80 }, { 128,  88 },
	{ 128,  96 }, { 128, 104 }, { 128, 112 }, { 120, 120 },
	{ 120, 120 }, { 112, 128 }, { 104, 128 }, {  96, 128 },
	{  88, 128 }, {  80, 128 }, {  72, 128 }, {  64, 128 },
	{  56, 128 }, {  48, 128 }, {  40, 128 }, {  32, 128 },
	{  24, 128 }, {  16, 128 }, {   8, 128 }, {   0, 128 },
};

/* Reverb presets, unused, but part of the layout */
static u_short reverb_presets[9][33] = {
	{
		0xfb28, 0x007d, 0x005b, 0x6d80, 0x54b8, 0xbed0, 0x0000, 0x0000, 0xba80, 0x5800, 0x5300,
		0x04d6, 0x0333, 0x03f0, 0x0227, 0x0374, 0x01ef, 0x0334, 0x01b5, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x01b4, 0x0136, 0x00b8, 0x005c, 0x8000, 0x8000,
	},
	{
		0xfc18, 0x0033, 0x0025, 0x70f0, 0x4fa8, 0xbce0, 0x4410, 0xc0f0, 0x9c00, 0x5280, 0x4ec0,
		0x03e4, 0x031b, 0x03a4, 0x02af, 0x0372, 0x0266, 0x031c, 0x025d, 0x025c, 0x018e, 0x022f,
		0x0135, 0x01d2, 0x00b7, 0x018f, 0x00b5, 0x00b4, 0x0080, 0x004c, 0x0026, 0x8000, 0x8000,
	},
	{
		0xf6f8, 0x00b1, 0x007f, 0x70f0, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xb4c0, 0x5280, 0x4ec0,
		0x0904, 0x076b, 0x0824, 0x065f, 0x07a2, 0x0616, 0x076c, 0x05ed, 0x05ec, 0x042e, 0x050f,
		0x0305, 0x0462, 0x02b7, 0x042f, 0x0265, 0x0264, 0x01b2, 0x0100, 0x0080, 0x8000, 0x8000,
	},
	{
		0xf204, 0x00e3, 0x00a9, 0x6f60, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xa680, 0x5680, 0x52c0,
		0x0dfb, 0x0b58, 0x0d09, 0x0a3c, 0x0bd9, 0x0973, 0x0b59, 0x08da, 0x08d9, 0x05e9, 0x07ec,
		0x04b0, 0x06ef, 0x03d2, 0x05ea, 0x031d, 0x031c, 0x0238, 0x0154, 0x00aa, 0x8000, 0x8000,
	},
	{
		0xea44, 0x01a5, 0x0139, 0x6000, 0x5000, 0x4c00, 0xb800, 0xbc00, 0xc000, 0x6000, 0x5c00,
		0x15ba, 0x11bb, 0x14c2, 0x10bd, 0x11bc, 0x0dc1, 0x11c0, 0x0dc3, 0x0dc0, 0x09c1, 0x0bc4,
		0x07c1, 0x0a00, 0x06cd, 0x09c2, 0x05c1, 0x05c0, 0x041a, 0x0274, 0x013a, 0x8000, 0x8000,
	},
	{
		0xe128, 0x033d, 0x0231, 0x7e00, 0x5000, 0xb400, 0xb000, 0x4c00, 0xb000, 0x6000, 0x5400,
		0x1ed6, 0x1a31, 0x1d14, 0x183b, 0x1bc2, 0x16b2, 0x1a32, 0x15ef, 0x15ee, 0x1055, 0x1334,
		0x0f2d, 0x11f6, 0x0c5d, 0x1056, 0x0ae1, 0x0ae0, 0x07a2, 0x0464, 0x0232, 0x8000, 0x8000,
	},
	{
		0xe000, 0x0001, 0x0001, 0x7fff, 0x7fff, 0x0000, 0x0000, 0x0000, 0x8100, 0x0000, 0x0000,
		0x1fff, 0x0fff, 0x1005, 0x0005, 0x0000, 0x0000, 0x1005, 0x0005, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1004, 0x1002, 0x0004, 0x0002, 0x8000, 0x8000,
	},
	{
		0xe000, 0x0001, 0x0001, 0x7fff, 0x7fff, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
		0x1fff, 0x0fff, 0x1005, 0x0005, 0x0000, 0x0000, 0x1005, 0x0005, 0x0000, 0x0000, 0x0000,
		0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x1004, 0x1002, 0x0004, 0x0002, 0x8000, 0x8000,
	},
	{
		0xfc8c, 0x0017, 0x0013, 0x70f0, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0x8500, 0x5f80, 0x54c0,
		0x0371, 0x02af, 0x02e5, 0x01df, 0x02b0, 0x01d7, 0x0358, 0x026a, 0x01d6, 0x011e, 0x012d,
		0x00b1, 0x011f, 0x0059, 0x01a0, 0x00e3, 0x0058, 0x0040, 0x0028, 0x0014, 0x8000, 0x8000,
	},
};
/* clang-format on */

static int sample_mask = 0;
static int sample_priority[VOICE_COUNT] = { 0 };

EffectTable *effect_bank;
Effect *sdr_effect;
u_char *sdr_current_header;
ChannelData *channel_data;

Program *sound_program;
Split *sdr_current_split;

u_short voice_volume(u_short index, u_short side);
void queue_key_off(u_short id, u_short index);
void key_delay(int units);
int allocate_sample_voice(int core, int priority);

short allocate_voice(void);
void queue_key_on(u_short id, u_short index);
u_short in_key_range(u_short mode, u_short index, u_short note);
u_short voice_pitch(u_short center, u_short note, short fine, u_short bend, u_short range);
u_short combine_pan(u_short pan, u_short offset);

void note_on(u_short id);
void update_modulation(void);
u_char *select_bank(u_short id);
u_short select_program(u_short id);
u_short note_off(u_short id);
void end_track(u_short id);
void change_tempo(u_short id);
void change_program(u_short id);
void set_modulation(u_short id);
void set_modulation_rate(u_short id);
void set_channel_volume(u_short id);
void set_channel_pan(u_short id);
void set_loop_count(u_short id);
void select_loop_param(u_short id);
void handle_loop(u_short id);
void pitch_bend(u_short id);
void read_delta(u_short id);
void read_event(u_short id);
void retire_voices(void);

void update_sound(void)
{
	short i, valid = 0;
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;

	retire_voices();
	for (i = 0; i < SEQUENCE_COUNT; seq++, i++) {
		if (seq->loaded == 1 && seq->playing == 1) {
			select_bank(i);
			while (seq->delay <= 0) {
				read_event(i);
				if (select_program(i) == 1)
					valid = 1;
				else {
					valid = 0;
					goto next_event;
				}
				switch (seq->status & MIDI_STATUS_MASK) {
				case MIDI_SYSEX:
					switch (seq->first) {
					case META_END_TRACK:
						end_track(i);
						goto flush_keys;
					case META_TEMPO:
						change_tempo(i);
						/* fall through */
					default:
						break;
					}
					break;
				case MIDI_PROGRAM:
					change_program(i);
					break;
				case MIDI_CONTROL:
					switch (seq->first) {
					case CC_MODULATION:
						set_modulation(i);
						break;
					case CC_BREATH:
						set_modulation_rate(i);
						break;
					case CC_DATA_MSB:
						set_loop_count(i);
						break;
					case CC_VOLUME:
						set_channel_volume(i);
						break;
					case CC_PAN:
						set_channel_pan(i);
						break;
					case CC_SUSTAIN:
						seq->cursor += 3;
						break;
					case CC_PORTAMENTO:
						break;
					case CC_INCREMENT:
						break;
					case CC_NRPN_LSB:
						select_loop_param(i);
						break;
					case CC_NRPN_MSB:
						handle_loop(i);
						break;
					default:
						break;
					}
					break;
				case MIDI_PITCH:
					pitch_bend(i);
					break;
				case MIDI_NOTE_OFF:
					note_off(i);
					break;
				case MIDI_POLY_PRESSURE:
					break;
				case MIDI_NOTE_ON:
					note_on(i);
					break;
				default:
					break;
				}
next_event:
				read_delta(i);
			}
flush_keys:
			if (valid == 1) {
				state->key_on |= seq->key_on;
				state->key_off |= seq->key_off;
				seq->key_on = seq->key_off = 0;
				valid = 0;
			}
			if (seq->tempo)
				seq->delay -= seq->step;
			if (seq->restart == 1) {
				seq->status = seq->loop_status;
				seq->running_status = seq->loop_status;
				seq->cursor = seq->loop_cursor;
				seq->restart = 0;
				seq->playing = 1;
				seq->delay = 0;
			}
		}
	}
	if (state->key_off) {
		sceSdSetSwitch(SD_S_KOFF | SOUND_CORE, state->key_off);
		key_delay(2);
	}
	if (state->key_on)
		sceSdSetSwitch(SD_S_KON | SOUND_CORE, state->key_on);
	state->key_off = state->key_on = 0;
	update_modulation();
}

void note_on(u_short id)
{
	short i, index, single, first, last;
	SpuVoiceAttr attr;
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;
	SoundVoice *voice = voices;
	u_int mix;

	seq += id;
	if (!seq->second) {
		note_off(id);
		seq->cursor -= 3;
		goto done;
	}
	if (sound_program->split_count == MIDI_UNSET) {
		first = last = seq->first - sound_program->base_note;
		single = 0;
	} else {
		if (sound_program->split_count & MIDI_HIGH_BIT) {
			last = sound_program->split_count - MIDI_HIGH_BIT;
			single = 0;
		} else {
			last = sound_program->split_count;
			single = 1;
		}
		first = 0;
	}
	for (i = first; i < last + 1; i++) {
		if (in_key_range(sound_program->split_count, i, seq->first) == 1) {
			index = allocate_voice();
			if (index == -1)
				goto done;
			sdr_current_split += i;
			voice += index;
			if (sdr_current_split->flags & SPLIT_HOLD) {
				voice->releasing = 0;
				voice->hold = 1;
			} else {
				voice->releasing = 1;
				voice->hold = 0;
			}
			voice->active = 1;
			voice->note = seq->first;
			voice->channel = seq->status & MIDI_CHANNEL_MASK;
			voice->sequence = id;
			voice->order = state->voices;
			voice->split_index = i;
			voice->phase = 0;
			voice->bank = seq->bank;
			voice->program_volume = sound_program->volume;
			voice->velocity = velocity_curve[seq->second + 2];
			voice->volume = sdr_current_split->volume;
			voice->left = pan_table[combine_pan(channel_data->pan, sdr_current_split->pan) >> 2][0];
			voice->right = pan_table[combine_pan(channel_data->pan, sdr_current_split->pan) >> 2][1];
			voice->channel_volume = channel_data->volume;
			voice->master = sdr_current_header[0];
			voice->fine = SIGNED_FINE(sdr_current_split->fine);
			voice->bend = channel_data->bend;
			voice->bend_range = sdr_current_split->bend_range;
			voice->period = channel_data->period;
			voice->center = sdr_current_split->center;
			voice->sweep_mode = sdr_current_split->sweep;
			voice->channel_pan = channel_data->pan;
			voice->split_pan = sdr_current_split->pan;
			if ((sdr_current_split->flags & SPLIT_VIBRATO) && channel_data->modulation) {
				voice->wave = sdr_current_split->wave;
				voice->vibrato = 1;
				voice->depth = channel_data->modulation;
			} else {
				voice->vibrato = 0;
				voice->depth = 0;
			}
			attr.voice = 1 << index;
			attr.a_mode = 0;
			attr.s_mode = 0;
			attr.r_mode = 0;
			attr.pitch = voice_pitch(sdr_current_split->center, seq->first,
			    SIGNED_FINE(sdr_current_split->fine), channel_data->bend, sdr_current_split->bend_range);
			attr.volume.left = voice_volume(index, 0);
			attr.volume.right = voice_volume(index, 1);
			attr.addr = (sdr_current_split->offset + sdr_sample_banks[seq->bank].address) << 3;
			attr.adsr1 = sdr_current_split->adsr1;
			attr.adsr2 = sdr_current_split->adsr2;
			sceSdSetParam(SD_VOICE(SOUND_CORE, index) | SD_VP_VOLL, attr.volume.left);
			sceSdSetParam(SD_VOICE(SOUND_CORE, index) | SD_VP_VOLR, attr.volume.right);
			sceSdSetParam(SD_VOICE(SOUND_CORE, index) | SD_VP_PITCH, attr.pitch);
			sceSdSetAddr(SD_VOICE(SOUND_CORE, index) | SD_VA_SSA, attr.addr);
			sceSdSetParam(SD_VOICE(SOUND_CORE, index) | SD_VP_ADSR1, attr.adsr1 | attr.a_mode);
			sceSdSetParam(SD_VOICE(SOUND_CORE, index) | SD_VP_ADSR2,
			    attr.adsr2 | attr.s_mode | attr.r_mode);
			if (sdr_current_split->flags & EFFECT_MIX) {
				mix = sceSdGetSwitch(SD_S_VMIXEL | SOUND_CORE) | (1 << index);
				sceSdSetSwitch(SD_S_VMIXEL | SOUND_CORE, mix);
				mix = sceSdGetSwitch(SD_S_VMIXER | SOUND_CORE) | (1 << index);
				sceSdSetSwitch(SD_S_VMIXER | SOUND_CORE, mix);
			} else {
				mix = sceSdGetSwitch(SD_S_VMIXEL | SOUND_CORE)
				    ^ (1 << index); /* NOTE: bug: toggles reverb instead of clearing it. */
				sceSdSetSwitch(SD_S_VMIXEL | SOUND_CORE, mix);
				mix = sceSdGetSwitch(SD_S_VMIXER | SOUND_CORE) ^ (1 << index);
				sceSdSetSwitch(SD_S_VMIXER | SOUND_CORE, mix);
			}
			queue_key_on(id, index);
			state->voices += state->voices < VOICE_COUNT;
			voice -= index;
			sdr_current_split -= i;
			if (single)
				break;
		}
	}
done:
	seq->cursor += 3;
}

#define BEND_VALUE(voice) ((short)((voice)->bend - BEND_CENTER) * (voice)->bend_range)

void update_modulation(void)
{
	SpuVoiceAttr attr;
	short i, wave, fine, note, range, bend;
	u_char *base;
	Sequence *seq = sdr_tracks;
	SoundVoice *voice = voices;

	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->active == 1 && voice->vibrato == 1 && voice->sequence < SEQUENCE_COUNT) {
			bank_header = (u_int *)sdr_sample_banks[seq->bank]
			                  .header; /* NOTE: bug: always uses the first sequence. */
			base = sdr_sample_banks[seq->bank].header + bank_header[BANK_WAVES];
			wave_offsets = (u_short *)base;
			wave_data = base;
			voice->phase += voice->period;
			if (voice->phase >= WAVE_CYCLE)
				voice->phase = voice->period >> 1;
			wave = wave_data[wave_offsets[voice->wave + 1] + (voice->phase >> 2)];
			note = voice->note + BEND_VALUE(voice) / BEND_CENTER;
			fine = voice->fine + BEND_VALUE(voice) / 4 % PITCH_STEPS;
			bend = wave * voice->depth / 255 - (u_int)((voice->depth + 1) / 2 - BEND_CENTER);
			range = 1;
			attr.voice = 1 << i;
			attr.pitch = voice_pitch(voice->center, note, fine, bend, range);
			sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_PITCH, attr.pitch);
		}
	}
}

void key_delay(int units)
{
	units *= KEY_DELAY_CYCLES;
	while (--units != -1)
		;
}

u_char *select_bank(u_short id)
{
	u_char *base;
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;

	seq += id;
	sequence_data = seq->data;
	state->header = base = sdr_sample_banks[seq->bank].header;
	bank_header = (u_int *)base;
	programs = (u_short *)(base + bank_header[BANK_PROGRAMS]);
	program_offsets = (u_short *)(base + bank_header[BANK_PROGRAMS]);
	velocity_curve = (u_char *)(base + bank_header[BANK_VELOCITY]);
	return base;
}

#define PROGRAM_INDEX(ch) sequence_data[((ch) << CHANNEL_SHIFT) + CHANNEL_OFFSET + 2]
#define PROGRAM_OFFSET(ch) programs[PROGRAM_INDEX(ch) + 1]

u_short select_program(u_short id)
{
	short channel;
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;

	seq += id;
	channel = seq->status & MIDI_CHANNEL_MASK;
	if (seq->status < MIDI_POLY_PRESSURE) {
		if (PROGRAM_OFFSET(channel) == NO_OFFSET || programs[0] < PROGRAM_INDEX(channel)
		    || bank_header[BANK_PROGRAMS] == -1) {
			seq->cursor += 3;
			return 0;
		}
	}
	sound_program = (Program *)(bank_header[BANK_PROGRAMS] + (u_int)state->header + PROGRAM_OFFSET(channel));
	sdr_current_split =
	    (Split *)(bank_header[BANK_PROGRAMS] + (u_int)state->header + PROGRAM_OFFSET(channel) + sizeof(Program));
	sdr_current_header = seq->data;
	channel_data = (ChannelData *)(seq->data + ((channel << CHANNEL_SHIFT) + CHANNEL_OFFSET));
	return 1;
}

short allocate_voice(void)
{
	short i, index = 0, oldest;
	SoundVoice *voice = voices;

	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (!voice->active && !voice->note)
			return i;
	}
	voice -= VOICE_COUNT;
	oldest = VOICE_COUNT;
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->releasing == 1 && voice->order < oldest) {
			oldest = voice->order;
			index = i;
		}
	}
	voice -= VOICE_COUNT;
	if (oldest != VOICE_COUNT) {
		for (i = 0; i < VOICE_COUNT; i++, voice++) {
			if (voice->order > oldest)
				voice->order = voice->order - 1;
		}
		return index;
	}
	return -1;
}

u_short note_off(u_short id)
{
	u_short i;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;

	seq += id;
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->active == 1 && voice->sequence == id && voice->note == seq->first && voice->bank == seq->bank
		    && voice->channel == (seq->status & MIDI_CHANNEL_MASK)) {
			voice->releasing = 1;
			queue_key_off(id, i);
		}
	}
	seq->cursor += 3;
	return id;
}

void queue_key_on(u_short id, u_short index)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	seq->key_on |= 1 << index;
}

void queue_key_off(u_short id, u_short index)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	seq->key_off |= 1 << index;
}

u_short in_key_range(u_short mode, u_short index, u_short note)
{
	if (mode == MIDI_UNSET) {
		mode = 1;
	} else {
		sdr_current_split += index;
		mode = sdr_current_split->low <= note && sdr_current_split->high >= note;
		sdr_current_split -= index;
	}
	return mode;
}

#define BEND_OFFSET(bend, range) (((bend) - BEND_CENTER) * (range) >> 2)

u_short voice_pitch(u_short center, u_short note, short fine, u_short bend, u_short range)
{
	if (note >= center) {
		return (pitch_table[((note - center) % SEMITONES << PITCH_SHIFT) + PITCH_CENTER
		            + BEND_OFFSET(bend, range) + fine]
		               * SAMPLE_RATE
		           << ((note - center) / SEMITONES))
		    / SD_SAMPLE_RATE;
	} else {
		return (pitch_table[((SEMITONES - (center - note) % SEMITONES) << PITCH_SHIFT) + PITCH_CENTER
		            + BEND_OFFSET(bend, range) + fine]
		               * SAMPLE_RATE
		           >> ((center - note) / SEMITONES + 1))
		    / SD_SAMPLE_RATE;
	}
}

u_short voice_volume(u_short index, u_short side)
{
	short result, gain;
	SoundVoice *voice = voices;

	voice += index;
	if (!side)
		gain = voice->left;
	else
		gain = voice->right;
	result = ((voice->master * voice->channel_volume * voice->program_volume * voice->velocity) >> 14)
	        * (voice->volume * gain)
	    >> 14;
	if (voice->sweep_mode)
		result = (result >> 7) | (voice->sweep_mode << 8);
	return result;
}

u_short combine_pan(u_short pan, u_short offset)
{
	short result = pan + (offset - MIDI_PAN_CENTER);

	if (result > MIDI_DATA_MAX)
		result = MIDI_DATA_MAX;
	if (result < 0)
		result = 0;
	return result;
}

void end_track(u_short id)
{
	short i;
	Sequence *seq = sdr_tracks;
	SoundVoice *voice = voices;

	seq += id;
	seq->cursor = EVENT_START;
	seq->playing = 0;
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->sequence == id) {
			voice->vibrato = 0;
			voice->bend = BEND_CENTER;
		}
	}
	seq->running_status = seq->status;
}

void change_tempo(u_short id)
{
	u_char *event;
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;

	seq += id;
	event = seq->data + seq->cursor;
	seq->tempo = (event[3] << 8) | event[2];
	seq->step = TICKS_PER_UPDATE(seq, state->rate);
	seq->cursor += 4;
}

void change_program(u_short id)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	channel_data->program_number = sequence_data[seq->cursor + 1];
	channel_data->bend = BEND_CENTER;
	channel_data->fine = FINE_CENTER;
	seq->cursor += 2;
}

void set_modulation(u_short id)
{
	u_short i;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;

	seq += id;
	channel_data->modulation = sequence_data[seq->cursor + 2];
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->active == 1 && voice->sequence == id && voice->channel == (seq->status & MIDI_CHANNEL_MASK)
		    && voice->bank == seq->bank) {
			voice->depth = sequence_data[seq->cursor + 2];
			voice->vibrato = 1;
		}
	}
	seq->cursor += 3;
}

void set_modulation_rate(u_short id)
{
	u_short i, period;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;

	seq += id;
	channel_data->period = period =
	    WAVE_CYCLE / (WAVE_LENGTH - sequence_data[seq->cursor + 2] * 58 / MIDI_DATA_MAX);
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->channel == (seq->status & MIDI_CHANNEL_MASK) && voice->bank == seq->bank
		    && voice->active == 1 && voice->sequence == id)
			voice->period = period;
	}
	seq->cursor += 3;
}

void set_channel_volume(u_short id)
{
	u_short i;
	SpuVoiceAttr attr;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;

	seq += id;
	channel_data->volume = sequence_data[seq->cursor + 2];
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->active == 1 && voice->releasing != 1 && voice->sequence == id && voice->bank == seq->bank
		    && voice->channel == (seq->status & MIDI_CHANNEL_MASK)) {
			voice->channel_volume = sequence_data[seq->cursor + 2];
			attr.voice = 1 << i;
			attr.volume.left = voice_volume(i, 0);
			attr.volume.right = voice_volume(i, 1);
			sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_VOLL, attr.volume.left);
			sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_VOLR, attr.volume.right);
		}
	}
	seq->cursor += 3;
}

void set_channel_pan(u_short id)
{
	u_short i;
	SpuVoiceAttr attr;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;

	seq += id;
	channel_data->pan = sequence_data[seq->cursor + 2];
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->channel == (seq->status & MIDI_CHANNEL_MASK) && voice->bank == seq->bank
		    && voice->sequence == id && voice->releasing != 1 && voice->active == 1) {
			voice->channel_pan = sequence_data[seq->cursor + 2];
			voice->left = pan_table[combine_pan(voice->channel_pan, voice->split_pan) >> 2][0];
			voice->right = pan_table[combine_pan(voice->channel_pan, voice->split_pan) >> 2][1];
			attr.voice = 1 << i;
			attr.volume.left = voice_volume(i, 0);
			attr.volume.right = voice_volume(i, 1);
			sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_VOLL, attr.volume.left);
			sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_VOLR, attr.volume.right);
		}
	}
	seq->cursor += 3;
}

void set_loop_count(u_short id)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	switch (seq->loop_mode) {
	case LOOP_PARAM_COUNT:
		seq->loop_count = seq->second;
		seq->loop_mode = LOOP_PARAM_COUNT;
		break;
	default:
		break;
	}
	seq->cursor += 3;
}

void select_loop_param(u_short id)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	switch (seq->loop_param) {
	case LOOP_PARAM_COUNT:
		seq->loop_count = seq->second;
		seq->loop_mode = LOOP_PARAM_COUNT;
		break;
	case LOOP_PARAM_RESERVED_1:
		break;
	case LOOP_PARAM_RESERVED_2:
		break;
	default:
		break;
	}
	seq->cursor += 3;
}

void handle_loop(u_short id)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	switch (seq->second) {
	case LOOP_START:
		seq->loop_status = seq->status;
		seq->loop_cursor = seq->cursor;
		seq->loop_param = LOOP_PARAM_COUNT;
		seq->loop_mode = LOOP_PARAM_COUNT;
		break;
	case LOOP_END:
		if (seq->loop_count == MIDI_DATA_MAX) {
			seq->restart = 1;
		} else if (seq->loop >= seq->loop_count) {
			seq->loop = 0;
			seq->loop_cursor = 0;
			seq->restart = 0;
		} else {
			seq->loop = seq->loop + 1;
			seq->restart = 1;
		}
		seq->loop_param = LOOP_PARAM_COUNT;
		break;
	default:
		break;
	}
	seq->cursor += 3;
}

void pitch_bend(u_short id)
{
	SpuVoiceAttr attr;
	u_short i;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;

	seq += id;
	channel_data->bend = sequence_data[seq->cursor + 1];
	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		if (voice->channel == (seq->status & MIDI_CHANNEL_MASK) && voice->bank == seq->bank
		    && voice->active == 1 && voice->sequence == id) {
			attr.voice = 1 << i;
			attr.pitch = voice_pitch(voice->center, voice->note, voice->fine, channel_data->bend,
			    sdr_current_split
			        ->bend_range); /* NOTE: bug: uses the current split instead of the voice range. */
			sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_PITCH, attr.pitch);
			voice->bend = sequence_data[seq->cursor + 1];
		}
	}
	seq->cursor += 2;
}

void read_delta(u_short id)
{
	int delta = 0, byte = 0;
	Sequence *seq = sdr_tracks;

	seq += id;
	do {
		delta <<= 7;
		byte = sequence_data[seq->cursor];
		delta |= byte & MIDI_DATA_MAX;
		seq->cursor++;
	} while (byte & MIDI_HIGH_BIT);
	if (seq->tempo)
		seq->delay += delta * (1 << TICK_SHIFT);
}

void read_event(u_short id)
{
	Sequence *seq = sdr_tracks;

	seq += id;
	if (sequence_data[seq->cursor] & MIDI_HIGH_BIT) {
		seq->running_status = sequence_data[seq->cursor];
		seq->status = sequence_data[seq->cursor];
	} else {
		seq->cursor = seq->cursor - 1;
		seq->status = seq->running_status;
	}
	seq->first = sequence_data[seq->cursor + 1];
	seq->second = sequence_data[seq->cursor + 2];
}

void retire_voices(void)
{
	u_short j, i, order;
	short level;
	Player *state = &sound_player_state;
	SoundVoice *voice = voices;

	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		level = sceSdGetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_ENVX);
		if ((short)(level & ENVELOPE_MAX) < 3 && voice->releasing == 1) {
			order = voice->order;
			voice -= i;
			for (j = 0; j < VOICE_COUNT; j++, voice++) {
				if (voice->order > order && voice->order != NO_VOICE)
					voice->order = voice->order - 1;
			}
			voice -= VOICE_COUNT;
			voice += i;
			memset(&voices[i], 0, sizeof(SoundVoice));
			voice->sequence = voice->order = voice->bank = NO_VOICE;
			state->voices -= state->voices > 0;
		}
	}
}

void init_sound(int mode)
{
	int i;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;
	sceSdEffectAttr attr;

	memset(sdr_tracks, 0, sizeof(sdr_tracks));
	memset(&sound_player_state, 0, sizeof(sound_player_state));
	memset(voices, 0, sizeof(voices));
	memset(sdr_sample_banks, 0, sizeof(sdr_sample_banks));
	memset(effect_bank, 0,
	    sizeof(effect_bank)); /* NOTE: bug: both sizes are pointer sizes, both pointers may be NULL */
	memset(sdr_effect, 0, sizeof(sdr_effect));
	for (i = 0; i < VOICE_COUNT; i++, voice++)
		voice->sequence = NO_VOICE;
	for (i = 0; i < SEQUENCE_COUNT; i++, seq++) {
		seq->loaded = 0;
		seq->playing = 0;
	}
	for (i = 0; i < BANK_COUNT; i++)
		sdr_sample_banks[i].loaded = 0;
	if (!mode)
		sceSdInit(SD_INIT_COLD);
	for (i = 0; i < 2; i++) {
		sceSdSetAddr(SD_A_EEA | i, RAM_SIZE - 1 - i * EFFECT_BYTES);
		sceSdGetEffectAttr(i, &attr);
		attr.depth_L = 0;
		attr.depth_R = 0;
		attr.mode |= SD_REV_MODE_CLEAR_WA;
		sceSdSetEffectAttr(i, &attr);
	}
	sceSdSetParam(SD_P_MMIX | SOUND_CORE, MIX_ALL);
	if (sceSdGetCoreAttr(SD_C_SPDIF_MODE) != SD_SPDIF_OUT_OFF)
		sceSdSetCoreAttr(SD_C_SPDIF_MODE, DEFAULT_SPDIF);
	sceSdSetCoreAttr(SD_C_EFFECT_ENABLE, 1);
	sceSdSetCoreAttr(SD_C_EFFECT_ENABLE | SOUND_CORE, 1);
	sceSdSetCoreAttr(SD_C_MUTE_ENABLE, 1);
	sceSdSetCoreAttr(SD_C_MUTE_ENABLE | SOUND_CORE, 1);
	sceSdSetCoreAttr(SD_C_IRQ_ENABLE, 0);
	sceSdSetCoreAttr(SD_C_IRQ_ENABLE | SOUND_CORE, 0);
}

void reset_sound(void)
{
	int i;
	Sequence *seq = sdr_tracks;

	sceSdSetSwitch(SD_S_KOFF, ALL_VOICES);
	sceSdSetSwitch(SD_S_KOFF | SOUND_CORE, ALL_VOICES);
	memset(sdr_tracks, 0, sizeof(sdr_tracks));
	memset(&sound_player_state, 0, sizeof(sound_player_state));
	memset(voices, 0, sizeof(voices));
	memset(sdr_sample_banks, 0, sizeof(sdr_sample_banks));
	memset(effect_bank, 0,
	    sizeof(effect_bank)); /* NOTE: bug: both sizes are pointer sizes, both pointers may be NULL */
	memset(sdr_effect, 0, sizeof(sdr_effect));
	for (i = 0, seq = sdr_tracks; i < SEQUENCE_COUNT; i++, seq++) {
		seq->loaded = 0;
		seq->playing = 0;
	}
	for (i = 0; i < BANK_COUNT; i++)
		sdr_sample_banks[i].loaded = 0;
	if (sceSdGetCoreAttr(SD_C_SPDIF_MODE) != SD_SPDIF_OUT_OFF)
		sceSdSetCoreAttr(SD_C_SPDIF_MODE, DEFAULT_SPDIF);
	sceSdSetCoreAttr(SD_C_EFFECT_ENABLE, 0);
	sceSdSetCoreAttr(SD_C_EFFECT_ENABLE | SOUND_CORE, 0);
	sceSdSetCoreAttr(SD_C_MUTE_ENABLE, 0);
	sceSdSetCoreAttr(SD_C_MUTE_ENABLE | SOUND_CORE, 0);
	sceSdSetCoreAttr(SD_C_IRQ_ENABLE, 1);
	sceSdSetCoreAttr(SD_C_IRQ_ENABLE | SOUND_CORE, 1);
}

short transfer_samples(u_char *src, u_int *header, u_int address)
{
	int i;
	u_int *words;

	if ((u_int)header > RAM_SIZE)
		return -1;
	words = header;
	if (words[HEADER_MAGIC] != BANK_MAGIC)
		return -1;
	sceSdVoiceTrans(SOUND_DMA, SD_TRANS_MODE_WRITE, src, (u_char *)address, words[BANK_BODY_SIZE]);
	for (i = 0; i < BANK_COUNT; i++) {
		if (!sdr_sample_banks[i].loaded) {
			sdr_sample_banks[i].loaded = 1;
			sdr_sample_banks[i].header = (u_char *)header;
			sdr_sample_banks[i].address = address / 8;
			return i;
		}
	}
	return -1;
}

short write_samples(u_char *src, u_char *dest, u_int size)
{
	sceSdVoiceTrans(SOUND_DMA, SD_TRANS_MODE_WRITE, src, dest, size);
	return 0;
}

short read_samples(u_char *spu_src, u_char *iop_dest, u_int size)
{
	sceSdVoiceTrans(SOUND_DMA, SD_TRANS_MODE_READ, iop_dest, spu_src, size);
	return 0;
}

short register_samples(u_int *header, u_int address)
{
	short i;
	u_int *words;

	if ((u_int)header > RAM_SIZE)
		return -1;
	words = header;
	if (words[HEADER_MAGIC] != BANK_MAGIC)
		return -1;
	for (i = 0; i < BANK_COUNT; i++) {
		if (!sdr_sample_banks[i].loaded) {
			sdr_sample_banks[i].loaded = 1;
			sdr_sample_banks[i].header = (u_char *)header;
			sdr_sample_banks[i].address = address / 8;
			return i;
		}
	}
	return -1;
}

void wait_transfer(void)
{
	sceSdVoiceTransStatus(SOUND_DMA, SD_TRANS_STATUS_WAIT);
}

short release_samples(short bank)
{
	short i;
	SoundVoice *voice = voices;

	if (bank < BANK_COUNT && bank >= 0 && sdr_sample_banks[bank].loaded == 1) {
		for (i = 0; i < VOICE_COUNT; i++, voice++) {
			if (voice->active == 1 && voice->bank == bank)
				return -1;
		}
		sdr_sample_banks[bank].loaded = 0;
		sdr_sample_banks[bank].header = NULL;
		sdr_sample_banks[bank].address = 0;
		return 0;
	} else {
		return -1;
	}
}

short register_sequence(short bank, u_int *header)
{
	short i;
	u_int *words = header;
	u_short *timing;
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;

	if (bank < BANK_COUNT && bank >= 0 && words[HEADER_MAGIC] == SEQUENCE_MAGIC) {
		for (i = 0; i < SEQUENCE_COUNT; i++, seq++) {
			if (!seq->loaded && !seq->playing) {
				if (sdr_sample_banks[bank].loaded == 1) {
					sequence_data = (u_char *)header;
					timing = (u_short *)header + 1;
					seq->loaded = 1;
					seq->playing = 0;
					seq->delay = 0;
					seq->data = (u_char *)header;
					seq->cursor = EVENT_START;
					seq->status = sequence_data[seq->cursor];
					seq->first = sequence_data[seq->cursor + 1];
					seq->second = sequence_data[seq->cursor + 2];
					seq->running_status = seq->status;
					seq->bank = bank;
					seq->resolution = timing[0];
					seq->tempo = timing[1];
					seq->step =
					    TICKS_PER_UPDATE(seq, state->rate); /* NOTE: bug: rate is zero until set. */
				} else {
					return -1;
				}
				return i;
			}
		}
		return -1;
	} else {
		return -1;
	}
}

short release_sequence(short id)
{
	Sequence *seq = sdr_tracks;

	if (id < 0 || id >= SEQUENCE_COUNT)
		return 0;
	seq += id;
	if (seq->playing == 1)
		return -1;
	else {
		seq->loaded = 0;
		seq->playing = 0;
		return 0;
	}
}

void set_effect_mode(short core, short mode)
{
	sceSdEffectAttr attr;

	sceSdGetEffectAttr(core, &attr);
	attr.mode = mode | SD_REV_MODE_CLEAR_WA;
	sceSdSetEffectAttr(core, &attr);
}

void set_effect_depth(short core, short left, short right)
{
	sceSdEffectAttr attr;

	sceSdGetEffectAttr(core, &attr);
	attr.depth_L = left;
	attr.depth_R = right;
	attr.mode |= SD_REV_MODE_CLEAR_WA;
	sceSdSetEffectAttr(core, &attr);
}

void set_effect_delay(short core, short delay)
{
	sceSdEffectAttr attr;

	sceSdGetEffectAttr(core, &attr);
	attr.delay = delay;
	sceSdSetEffectAttr(core, &attr);
	sceSdSetSwitch(SD_S_VMIXEL | core, ALL_VOICES);
	sceSdSetSwitch(SD_S_VMIXER | core, ALL_VOICES);
	sceSdSetParam(SD_P_MMIX | core, MIX_EFFECT);
}

void set_effect_feedback(short core, short feedback)
{
	sceSdEffectAttr attr;

	sceSdGetEffectAttr(core, &attr);
	attr.feedback = feedback;
	sceSdSetEffectAttr(core, &attr);
	sceSdSetSwitch(SD_S_VMIXEL | core, ALL_VOICES);
	sceSdSetSwitch(SD_S_VMIXER | core, ALL_VOICES);
	sceSdSetParam(SD_P_MMIX | core, MIX_EFFECT);
}

void set_tick_rate(short rate)
{
	Player *state = &sound_player_state;

	state->rate = rate;
}

int voice_mask(short core)
{
	int i, mask = 0;
	SoundVoice *voice = voices;

	for (i = 0; i < VOICE_COUNT; i++, voice++) {
		switch (core) {
		case EFFECT_CORE:
			break;
		case SOUND_CORE:
			mask |= voice->active == 1 ? 1 << i : 0 << i;
			break;
		default:
			break;
		}
	}
	return mask;
}

void set_master_volume(short core, short left, short right)
{
	sceSdSetParam(SD_P_MVOLL | core, left);
	sceSdSetParam(SD_P_MVOLR | core, right);
}

short set_sequence_volume(short id, short volume)
{
	short i, previous;
	SpuVoiceAttr attr;
	Sequence *seq = sdr_tracks;
	SoundVoice *voice = voices;

	if (id < SEQUENCE_COUNT && id >= 0 && volume < MIDI_UNITY) {
		seq += id;
		if (seq->loaded == 1) {
			sdr_current_header = seq->data;
			previous = sdr_current_header[0];
			sdr_current_header[0] = volume;
			channel_data = (ChannelData *)(seq->data + CHANNEL_OFFSET);
			for (i = 0; i < VOICE_COUNT; i++, voice++) {
				if (voice->active == 1 && voice->sequence == id && voice->bank == seq->bank) {
					voice->master = sdr_current_header[0];
					attr.voice = 1 << i;
					attr.volume.left = voice_volume(i, 0);
					attr.volume.right = voice_volume(i, 1);
					sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_VOLL, attr.volume.left);
					sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_VOLR, attr.volume.right);
				}
			}
			return previous;
		} else {
			return -1;
		}
	} else {
		return -1;
	}
}

int play_bgm(short id)
{
	int result;
	Sequence *seq = sdr_tracks;

	if (id < 0 || id >= SEQUENCE_COUNT)
		return 0;
	seq += id;
	bank_header = (u_int *)sdr_sample_banks[seq->bank].header;
	if (seq->loaded == 1 && sdr_sample_banks[seq->bank].loaded == 1 && bank_header[BANK_PROGRAMS] != -1) {
		seq->playing = 1;
		seq->paused = 0;
		result = 1;
	} else {
		printf("no such bgm no = %d\n", id);
		result = 0;
	}
	seq->stopped = 0;
	return result;
}

enum {
	STOP,
	STOP_NOW,
	PAUSE,
	PAUSE_NOW
};

int control_bgm(short id, short mode, int release)
{
	int result; /* NOTE: bug: unset on resume, PAUSE_NOW or an unknown mode */
	SpuVoiceAttr attr;
	u_short i, immediate = 0;
	SoundVoice *voice = voices;
	Sequence *seq = sdr_tracks;
	u_short adsr;

	if (id < 0 || id >= SEQUENCE_COUNT)
		return 0;
	seq += id;
	bank_header = (u_int *)sdr_sample_banks[seq->bank].header;
	if (seq->loaded == 1 && sdr_sample_banks[seq->bank].loaded == 1 && bank_header[BANK_PROGRAMS] != -1) {
		switch (mode) {
		case STOP:
			seq->cursor = EVENT_START;
			seq->playing = 0;
			seq->stopped = 1;
			seq->paused = 0;
			seq->loop = 0;
			seq->delay = 0;
			break;
		case STOP_NOW:
			seq->cursor = EVENT_START;
			seq->playing = 0;
			seq->stopped = 1;
			seq->paused = 0;
			seq->loop = 0;
			seq->delay = 0;
			immediate = 1;
			break;
		case PAUSE:
			if (seq->playing == 1) {
				seq->playing = 0;
				seq->paused = 1;
			} else if (!seq->stopped) {
				seq->playing = 1;
				seq->paused = 0;
				goto done;
			}
			break;
		case PAUSE_NOW: /* NOTE: bug: falls through without keying off the voices */
			if (seq->playing == 1) {
				seq->playing = 0;
				seq->paused = 1;
			} else if (!seq->stopped) {
				seq->playing = 1;
				seq->paused = 0;
				goto done;
			}
			immediate = 1; /* redundant as written */
			/* fall through */
		default:
			goto done;
		}
		for (i = 0; i < VOICE_COUNT; i++, voice++) {
			if (voice->sequence == id) {
				voice->active = 0;
				voice->releasing = 1;
				voice->bend = BEND_CENTER;
				voice->vibrato = 0;
				voice->depth = 0;
				queue_key_off(id, i);
				if (immediate == 1) {
					attr.voice = 1 << i;
					attr.adsr1 = 0;
					attr.adsr2 = 0;
					sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_ADSR1, attr.adsr1);
					sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_ADSR2, attr.adsr2);
				} else if (release) {
					attr.voice = 1 << i;
					attr.rr = release;
					adsr = sceSdGetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_ADSR2);
					adsr = (adsr & ~ADSR2_RELEASE_MASK) | attr.rr;
					sceSdSetParam(SD_VOICE(SOUND_CORE, i) | SD_VP_ADSR2, adsr);
				}
			}
		}
		channel_data = (ChannelData *)(seq->data + CHANNEL_OFFSET);
		for (i = 0; i < MIDI_CHANNELS; i++, channel_data++)
			channel_data->modulation = 0;
		sceSdSetSwitch(SD_S_KOFF | SOUND_CORE, seq->key_off);
		key_delay(2);
		seq->key_off = 0;
		result = 1;
done:;
	} else {
		printf("no such bgm no = %d\n", id);
		result = 0;
	}
	return result;
}

int set_tempo(short id, short tempo)
{
	Sequence *seq = sdr_tracks;
	Player *state = &sound_player_state;

	if (id < 0 || id >= SEQUENCE_COUNT)
		return 0;
	seq += id;
	if (tempo >= 0 && tempo <= MAX_TEMPO) {
		seq->tempo = tempo;
		seq->step = TICKS_PER_UPDATE(seq, state->rate);
	}
	return 1;
}

short get_tempo(short id)
{
	Sequence *seq = sdr_tracks;

	if (id < 0 || id >= SEQUENCE_COUNT)
		return 0;
	seq += id;
	return seq->tempo;
}

short sequence_status(short id)
{
	return 0;
}

short bgm_channel_status(short id, short channel, short value)
{
	return 0;
}

void clear_samples(u_int size)
{
	int i;
	/* One DMA block of silence. */
	u_int silence[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

	for (i = 0; i < size / sizeof(silence); i++) {
		sceSdVoiceTrans(SOUND_DMA, SD_TRANS_MODE_WRITE, (u_char *)silence,
		    (u_char *)(SPU_START + i * sizeof(silence)), sizeof(silence));
		sceSdVoiceTransStatus(SOUND_DMA, SD_TRANS_STATUS_WAIT);
	}
}

#define VOICE_SETTLE 1536

int play_sample(short bank, short sample)
{
	SpuVoiceAttr attr;
	long index;
	EffectTable *table;
	int *header;
	u_int mix;

	if (bank < 0 || bank >= BANK_COUNT)
		return -1;
	if (!sdr_sample_banks[bank].loaded) {
		printf("no such se no = %d\n", sample);
		return -1;
	}
	header = (int *)sdr_sample_banks[bank].header;
	if (header[BANK_EFFECTS] < 0)
		table = (EffectTable *)sdr_sample_banks[bank].header;
	else
		table = (EffectTable *)(sdr_sample_banks[bank].header + header[BANK_EFFECTS]);
	effect_bank = table;
	sdr_effect = (Effect *)(table + 1);
	sdr_effect += sample;
	if (effect_bank->count < sample)
		return -1;
	if ((index = allocate_sample_voice(EFFECT_CORE, 0)) == -1)
		return -1;
	attr.voice = 1 << index;
	attr.a_mode = 0;
	attr.s_mode = 0;
	attr.r_mode = 0;
	attr.pitch = sdr_effect->pitch * SAMPLE_RATE / SD_SAMPLE_RATE;
	attr.volume.left = sdr_effect->left * effect_bank->volume >> 7;
	attr.volume.right = sdr_effect->right * effect_bank->volume >> 7;
	attr.addr = (sdr_sample_banks[bank].address << 3) + sdr_effect->offset;
	attr.adsr1 = sdr_effect->adsr1;
	attr.adsr2 = sdr_effect->adsr2;
	sceSdSetParam(SD_VOICE(EFFECT_CORE, index) | SD_VP_VOLL, attr.volume.left);
	sceSdSetParam(SD_VOICE(EFFECT_CORE, index) | SD_VP_VOLR, attr.volume.right);
	sceSdSetParam(SD_VOICE(EFFECT_CORE, index) | SD_VP_PITCH, attr.pitch);
	sceSdSetAddr(SD_VOICE(EFFECT_CORE, index) | SD_VA_SSA, attr.addr);
	sceSdSetParam(SD_VOICE(EFFECT_CORE, index) | SD_VP_ADSR1, attr.adsr1 | attr.a_mode);
	sceSdSetParam(SD_VOICE(EFFECT_CORE, index) | SD_VP_ADSR2, attr.adsr2 | attr.s_mode | attr.r_mode);
	mix = sceSdGetSwitch(SD_S_VMIXEL) | (sdr_effect->mix & EFFECT_MIX ? 1 << index : 0 << index);
	sceSdSetSwitch(SD_S_VMIXEL, mix);
	mix = sceSdGetSwitch(SD_S_VMIXER) | (sdr_effect->mix & EFFECT_MIX ? 1 << index : 0 << index);
	sceSdSetSwitch(SD_S_VMIXER, mix);
	mix = sceSdGetSwitch(SD_S_VMIXEL)
	    ^ (!(sdr_effect->mix & EFFECT_MIX) ? 1 << index
	                                       : 0 << index); /* NOTE: bug: toggles reverb when disabled. */
	sceSdSetSwitch(SD_S_VMIXEL, mix);
	mix = sceSdGetSwitch(SD_S_VMIXER) ^ (!(sdr_effect->mix & EFFECT_MIX) ? 1 << index : 0 << index);
	sceSdSetSwitch(SD_S_VMIXER, mix);
	sceSdSetSwitch(SD_S_KON, 1 << index);
	return index;
}

int set_sample_volume(short bank, short volume)
{
	int *header;

	if (bank < 0 || bank >= BANK_COUNT)
		return -1;
	if (!sdr_sample_banks[bank].loaded)
		return -1;
	header = (int *)sdr_sample_banks[bank].header;
	if (header[BANK_EFFECTS] < 0)
		effect_bank = (EffectTable *)sdr_sample_banks[bank].header;
	else
		effect_bank = (EffectTable *)(sdr_sample_banks[bank].header + header[BANK_EFFECTS]);
	effect_bank->volume = volume;
	return 0;
}

void enable_effect(int core, int value)
{
	sceSdSetCoreAttr(SD_C_EFFECT_ENABLE | core, value);
}

void set_spdif(int mode)
{
	if (mode & RAW_SPDIF)
		sceSdSetCoreAttr(SD_C_SPDIF_MODE, mode & 0xffff);
	else if (mode == SD_SPDIF_OUT_OFF)
		sceSdSetCoreAttr(SD_C_SPDIF_MODE, SD_SPDIF_OUT_OFF);
	else
		sceSdSetCoreAttr(SD_C_SPDIF_MODE, DEFAULT_SPDIF);
}

int allocate_sample_voice(int core, int priority)
{
	int i, quietest = -1, silent = 0, available = -1, index;
	u_short level, minimum = ENVELOPE_MAX;

	for (i = 0; i < VOICE_SETTLE; i++)
		;
	for (i = 0; i < VOICE_COUNT; i++) {
		level = sceSdGetParam(SD_VOICE(core, i) | SD_VP_ENVX);
		if (~sample_mask >> i & 1)
			available = i;
		if (minimum > level && sample_priority[i] <= priority) {
			minimum = level;
			quietest = i;
		}
		if (level < 2) {
			silent |= 1 << i;
			sample_priority[i] = 0;
		}
	}
	if (available == -1) {
		if (quietest == -1)
			return -1;
		else {
			sample_priority[quietest] = priority;
			index = quietest;
		}
	} else {
		sample_priority[available] = priority;
		index = available;
	}
	sample_mask &= ~silent;
	sample_mask |= 1 << index;
	return index;
}
