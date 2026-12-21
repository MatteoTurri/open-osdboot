/* modmidi: Playback time is measured in ticks. Tempo is microseconds per quarter note. */

#include <stdio.h>
#include "midi.h"

#define TEMPO_BYTES 3
#define NRPN_LOOP_START 0
#define NRPN_LOOP_END 1
#define ROUTING_GROUP_SIZE 4
#define ROUTING_GROUP_MASK 0x0f
#define NOTE_GROUP_MASK 0xf0
#define NOTE_VELOCITY_MASK 0x0f

u_short channel_bits[MIDI_CHANNELS] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768 };

MidiLoop *find_loop(MidiLoop *loop, u_char id)
{
	int i;

	for (i = MIDI_LOOPS - 1; i != -1; i--, loop++)
		if (loop->id == id)
			return loop;
	return NULL;
}

static sceMidiLoopInfo loop_control = { sceMidiLoopInfoType_Midi };

void handle_loop(sceMidiEnv *env, Playback *playback, u_char controller, u_char value, sceCslBuffGrp *outputs)
{
	MidiLoop *loop;
	int loop_parameter;
	int i;

	switch (controller) {
	case CC_NRPN_MSB:
		playback->nrpn = value;
		playback->loop_id = MIDI_UNSET;
		break;
	case CC_NRPN_LSB:
		break;
	case CC_DATA_MSB:
		playback->loop_id = value;
		if (playback->nrpn != NRPN_LOOP_START)
			break;
		loop = find_loop(playback->loops, value);
		if (!loop) {
			for (loop = playback->loops, i = MIDI_LOOPS - 1; i != -1; i--, loop++)
				if (loop->id == MIDI_UNSET)
					break;
		} else if (loop->count != MIDI_UNSET && midi_debug) {
			loop_parameter = value;
			printf("loop start duplext %d\n", loop_parameter);
		}
		if (loop) {
			loop->id = value; /* NOTE: bug: a full table leaves loop past the end. */
			loop->count = MIDI_UNSET;
			loop->status = playback->status;
			loop->skip_delta = playback->skip_delta;
			loop->tick = playback->tick;
			loop->cursor = playback->cursor;
		} else if (midi_debug) {
			printf("loop table overflow\n");
		}
		break;
	case CC_DATA_LSB:
		loop_parameter = MIDI_UNSET;
		if (playback->nrpn != NRPN_LOOP_END || playback->loop_id == MIDI_UNSET
		    || (env->status & sceMidiStat_noLoop) || !outputs)
			break;
		loop = find_loop(playback->loops, playback->loop_id);
		if (loop) {
			if (loop->count == loop_parameter)
				loop->count = value;
			if (!value || loop->count) {
				if (!env->repeatCallBack)
					goto repeat;
				loop_control.loopTimes = value;
				loop_control.loopCount = value - loop->count + 1;
				loop_control.loopId = loop->id;
				if (env->repeatCallBack(&loop_control, env->repeatCallBackPrivateData))
					goto repeat;
			}
			loop->count = loop_parameter;
			break;

repeat:
			playback->cursor = loop->cursor;
			playback->tick = env->position = loop->tick;
			playback->skip_delta = loop->skip_delta;
			playback->status = loop->status;
			if (value)
				loop->count--;
		} else if (midi_debug) {
			printf("not found loop start %d\n", playback->loop_id);
		}
		break;
	}
}

void update_tick_period(Playback *playback)
{
	u_int period = playback->usec_per_quarter * MIDI_UNITY
	    / playback->ticks_per_quarter; /* NOTE: bug: unchecked zero division field. */

	playback->tick_period = (period << 8) / playback->tempo_scale; /* NOTE: bug: scale can be zero. */
}

/* MIDI variable-length quantities carry seven data bits per byte. */
static inline u_int decode_quantity(Playback *playback)
{
	u_char *cursor = playback->cursor;
	u_int value = 0;
	u_char byte;

	do {
		byte = *cursor++;
		value = (value << 7) + (byte & MIDI_DATA_MAX);
	} while (byte & MIDI_CONTINUE);
	playback->cursor = cursor;
	return value;
}

u_int read_quantity(Playback *playback)
{
	return decode_quantity(playback);
}

u_int read_delta(Playback *playback)
{
	u_int delta = 0;

	if (playback->skip_delta) {
		playback->skip_delta = 0;
	} else {
		delta = decode_quantity(playback);
		playback->tick += delta;
	}
	return delta;
}

void skip_event(Playback *playback)
{
	u_int length;

	playback->cursor--;
	length = read_quantity(playback);
	playback->cursor += length;
}

int parse_meta_event(sceMidiEnv *env, Playback *playback, u_char type)
{
	u_int length = read_quantity(playback);

	if (env->metaMsgCallBack
	    && !env->metaMsgCallBack(type, playback->cursor, length, env->metaMsgCallBackPrivateData)) {
		playback->cursor += length;
		return type != META_END_TRACK;
	}
	switch (type) {
	case META_TEMPO:
		if (length != TEMPO_BYTES) {
			if (midi_debug)
				printf("parseMetaEvent tempo length error %d\n", length);
			return 0;
		}
		playback->usec_per_quarter = playback->cursor[0] << 16;
		playback->usec_per_quarter += playback->cursor[1] << 8;
		playback->usec_per_quarter += playback->cursor[2];
		if (midi_verbose)
			printf("TEMPO = %d\n", USEC_PER_MINUTE / playback->usec_per_quarter);
		playback->cursor += TEMPO_BYTES;
		update_tick_period(playback);
		break;
	case META_END_TRACK:
		env->status |= sceMidiStat_dataEnd;
		return 0;
	default:
		playback->cursor += length;
		break;
	}
	return 1;
}

sceCslBuffCtx *get_buffer(u_int index, sceCslBuffGrp *list)
{
	if (index >= list->buffNum)
		return NULL;
	return &list->buffCtx[index];
}

void parse_exclusive(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs)
{
	u_int length = read_quantity(playback);
	u_int mask, index, step;

	if (env->excMsgCallBack && !env->excMsgCallBack(playback->cursor, length, env->excMsgCallBackPrivateData))
		goto consumed;
	if (!outputs)
		goto consumed;
	for (mask = env->excOutPort, index = 0; mask; mask >>= step, index += step) {
		step = 1;
		if (mask & 1) {
			sceCslBuffCtx *buffer = get_buffer(index, outputs);

			if (buffer) {
				sceCslMidiStream *out = buffer->buff;

				if (out->buffsize >= out->validsize + length + sizeof(sceCslMidiStream) + 1) {
					u_char *dst = out->data + out->validsize;
					const u_char *src = playback->cursor;
					u_int count = length;

					out->validsize += length + 1;
					*dst++ = MIDI_SYSEX;
					while (count--)
						*dst++ = *src++;
				} else if (midi_debug) {
					printf("paesExcEvent Buffer OverRun\n");
				}
			}
		} else if (mask & ROUTING_GROUP_MASK) {
			step = ROUTING_GROUP_SIZE; /* NOTE: bug: skips enabled outputs in the group. */
		}
	}
consumed:
	playback->cursor += length;
}

void send_message(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs, u_int message, u_int size)
{
	u_int channel, mask, index, step;

	message &= MIDI_MESSAGE_MASK;
	if (env->chMsgCallBack) {
		message = env->chMsgCallBack(message, env->chMsgCallBackPrivateData);
		if (message == sceMidi_ChMsgNoData)
			return;
	}
	channel = message & MIDI_CHANNEL_MASK;
	playback->channel_mask |= channel_bits[channel];
	if (!outputs)
		return;
	for (mask = env->outPort[channel], index = 0; mask; mask >>= step, index += step) {
		step = 1;
		if (mask & 1) {
			sceCslBuffCtx *buffer = get_buffer(index, outputs);

			if (buffer) {
				sceCslMidiStream *out = buffer->buff;

				if (out->buffsize < out->validsize + size + sizeof(sceCslMidiStream)) {
					if (midi_debug)
						printf("sendChMsg Buffer OverRun\n");
				} else {
					u_int data = message;
					u_char *dst = out->data + out->validsize;
					u_int count = size;

					out->validsize += size;
					while (count--) {
						*dst++ = data;
						data >>= 8;
					}
				}
			}
		} else if (!(mask & ROUTING_GROUP_MASK)) {
			step = ROUTING_GROUP_SIZE;
		}
	}
}

u_int channel_volume(Playback *playback, u_char channel)
{
	u_int product = playback->channel_volume[channel] * playback->channel_scale[channel] * playback->volume;
	u_int volume = product / (sceMidi_Volume0db * sceMidi_Volume0db);

	if (volume > MIDI_DATA_MAX)
		volume = MIDI_DATA_MAX;
	return volume;
}

/* A high data bit suppresses the delta time before the next event. */
int process_events(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs)
{
	while (playback->tick <= env->position) {
		u_char status = *playback->cursor;
		u_char first, second;
		u_int message, size;
		u_char channel;

		playback->cursor++;
		if (status & MIDI_HIGH_BIT) {
			first = *playback->cursor++;
		} else if (playback->status) {
			first = status;
			status = playback->status;
		} else {
			if (midi_debug)
				printf("playEnv running status error %02x %02x\n", status, playback->status);
			return 0;
		}
		if (status < MIDI_SYSEX) {
			message = status | (first << 8);
			playback->status = status;
			channel = status & MIDI_CHANNEL_MASK;
			switch (status & MIDI_STATUS_MASK) {
			case MIDI_PROGRAM:
				playback->channels[channel].program = first & MIDI_DATA_MAX;
				/* fall through */
			case MIDI_PRESSURE:
			case MIDI_NOTE_OFF:
				second = 0;
				size = 2;
				break;
			case MIDI_POLY_PRESSURE:
				if (playback->messages) {
					const sceSeqMidiCompBlock *table = playback->messages;
					/* The low nibble expands to a velocity in steps of eight. */
					u_int index = (first & NOTE_GROUP_MASK) | channel;
					u_int offset = index * 2;

					if (offset < table->compTableSize) {
						const u_char *note;

						message = table->compTable[offset];
						note = table->compTable + offset + 1;
						message |= *note << 8;
						message |= (((first & NOTE_VELOCITY_MASK) << 3) | 7) << 16;
						size = 3;
					} else {
						size = 0;
					}
					second = 0;
					break;
				}
				second = *playback->cursor++;
				message |= second << 16;
				size = 3;
				break;
			case MIDI_CONTROL:
				second = *playback->cursor++;
				message |= second << 16;
				size = 3;
				switch (first) {
				case CC_BANK:
					playback->channels[channel].bank = second & MIDI_DATA_MAX;
					break;
				case CC_MODULATION:
					playback->channels[channel].modulation = second & MIDI_DATA_MAX;
					break;
				case CC_BREATH:
					playback->channels[channel].breath = second & MIDI_DATA_MAX;
					break;
				case CC_PORTAMENTO_TIME:
					playback->channels[channel].portamento_time = second & MIDI_DATA_MAX;
					break;
				case CC_VOLUME:
					playback->channel_volume[channel] = second & MIDI_DATA_MAX;
					playback->channels[channel].volume = second & MIDI_DATA_MAX;
					second = (second & MIDI_CONTINUE) | channel_volume(playback, channel);
					message = (message & MIDI_FIRST_TWO_BYTES) | (second << 16);
					size = 3; /* redundant as written */
					break;
				case CC_PAN:
					playback->channels[channel].pan = second & MIDI_DATA_MAX;
					break;
				case CC_EXPRESSION:
					playback->channels[channel].expression = second & MIDI_DATA_MAX;
					break;
				case CC_SUSTAIN:
					playback->channels[channel].sustain = second & MIDI_DATA_MAX;
					break;
				case CC_PORTAMENTO:
					playback->channels[channel].portamento = second & MIDI_DATA_MAX;
					break;
				case CC_OUTPUT_PORT:
					env->outPort[channel] = 1 << (second & MIDI_CHANNEL_MASK);
					break;
				case CC_DATA_MSB:
				case CC_DATA_LSB:
				case CC_NRPN_MSB:
				case CC_NRPN_LSB:
					handle_loop(env, playback, first, second & MIDI_DATA_MAX, outputs);
					break;
				}
				break;
			case MIDI_NOTE_ON:
			case MIDI_PITCH:
				second = *playback->cursor++;
				message |= second << 16;
				size = 3;
				if (status >= MIDI_PITCH)
					playback->channels[channel].pitch_bend =
					    message >> 8; /* NOTE: bug: a continuation bit prevents restoration. */
				break;
			default:
				if (midi_debug)
					printf("playEnv unknown status %02x\n", status);
				return 0;
			}
			if (size)
				send_message(env, playback, outputs, message, size);
			playback->skip_delta = (first | second) & MIDI_CONTINUE;
		} else {
			playback->skip_delta = 0;
			switch (status) {
			case MIDI_META:
				if (!parse_meta_event(env, playback, first))
					return 0;
				break;
			case MIDI_SYSEX:
				parse_exclusive(env, playback, outputs);
				break;
			case MIDI_END_SYSEX:
				skip_event(playback);
				break;
			default:
				if (midi_debug)
					printf("playEnv unknown status %02x\n", status);
				return 0;
			}
		}
		read_delta(playback);
	}
	return 1;
}

void silence_track(sceMidiEnv *env, sceCslBuffGrp *outputs)
{
	Playback *playback = PLAYBACK(env);
	u_int channel;

	for (channel = 0; channel < MIDI_CHANNELS; channel++) {
		if (playback->channel_mask & channel_bits[channel]) {
			send_message(env, playback, outputs, CONTROL_MESSAGE(CC_SUSTAIN, 0) | channel, 3);
			send_message(env, playback, outputs, CONTROL_MESSAGE(CC_ALL_NOTES_OFF, 0) | channel, 3);
		}
	}
	playback->channel_mask = 0;
}

void play_track(sceMidiEnv *env, sceCslBuffGrp *outputs)
{
	Playback *playback = PLAYBACK(env);
	u_int elapsed = playback->elapsed + midi_interval;

	for (;;) {
		if (!process_events(env, playback, outputs)) {
			env->status &= ~sceMidiStat_inPlay;
			silence_track(env, outputs);
			elapsed = 0;
			break;
		}
		if (elapsed < playback->tick_period)
			break;
		elapsed -= playback->tick_period;
		env->position++;
	}
	playback->elapsed = elapsed;
}
