/* modhsyn: Dispatch of MIDI and sound effect messages to the synthesizer. */

#include <stdio.h>
#include "hsyn.h"
#include "sound.h"

void reset_controllers(Channel *channel)
{
	set_sustain(channel, 0);
	set_pitch_bend(channel, BEND_CENTER >> 7, 0);
	set_breath(channel, 0);
	set_modulation(channel, 0);
	set_volume(channel, MIDI_DATA_MAX);
	set_pan(channel, MIDI_PAN_CENTER);
	set_expression(channel, MIDI_DATA_MAX);
	set_portamento(channel, 0);
}

#define NRPN_EFFECT_TYPE 2
#define NRPN_EFFECT_PARAMETER 3

void control_change(SynthState *state, Channel *channel, u_char controller, u_char value)
{
	switch (controller) {
	case CC_BANK:
		channel->bank_index = value;
		break;
	case CC_MODULATION:
		set_modulation(channel, value);
		break;
	case CC_BREATH:
		set_breath(channel, value);
		break;
	case CC_PORTAMENTO_TIME:
		set_portamento_time(channel, value);
		break;
	case CC_VOLUME:
		set_volume(channel, value);
		break;
	case CC_PAN:
		set_pan(channel, value);
		break;
	case CC_EXPRESSION:
		set_expression(channel, value);
		break;
	case CC_SUSTAIN:
		set_sustain(channel, value);
		break;
	case CC_PORTAMENTO:
		set_portamento(channel, value);
		break;
	case CC_PORTAMENTO_CONTROL:
		set_portamento_note(channel, value);
		break;
	case CC_ALL_SOUND_OFF:
		all_sound_off(channel);
		break;
	case CC_RESET_CONTROLLERS:
		reset_controllers(channel);
		break;
	case CC_ALL_NOTES_OFF:
		all_notes_off(channel);
		break;
	case CC_NRPN_MSB:
		channel->nrpn = value;
		channel->parameter = channel->value = MIDI_UNSET;
		break;
	case CC_NRPN_LSB:
		channel->parameter = value;
		break;
	case CC_DATA_MSB:
		channel->value = value;
		if (channel->parameter != MIDI_UNSET) {
			switch (channel->nrpn) {
			case NRPN_EFFECT_TYPE:
				set_effect_type(channel->parameter, channel->value);
				break;
			case NRPN_EFFECT_PARAMETER:
				set_effect_parameter(channel->parameter, channel->value);
				break;
			}
		}
		channel->nrpn = channel->parameter = channel->value = MIDI_UNSET;
		break;
	}
}

void handle_message(sceHSynEnv *env, u_int index, u_char status, u_char first, u_char second)
{
	SynthState *state = SYNTH_STATE(env);
	Channel *channel = &state->channels[status & MIDI_CHANNEL_MASK];

	switch (status & MIDI_STATUS_MASK) {
	case MIDI_NOTE_ON:
		if (second) {
			note_on(env, channel, index, first, second, MIDI_UNSET);
			break;
		}
		/* fall through */
	case MIDI_NOTE_OFF:
		note_off(channel, first, MIDI_UNSET);
		break;
	case MIDI_CONTROL:
		control_change(state, channel, first, second);
		break;
	case MIDI_PROGRAM:
		select_program(state, channel, first);
		break;
	case MIDI_PITCH:
		set_pitch_bend(channel, second, first);
		break;
	case MIDI_POLY_PRESSURE:
	case MIDI_PRESSURE:
		break;
	}
}

#define EX1_SIZE 4
#define EX2_SIZE 6

void handle_exclusive(sceHSynEnv *env, const u_char *data, u_int length)
{}

void handle_extended(sceHSynEnv *env, u_int index, u_char status, const u_char *data)
{
	u_char command = *data++;
	u_char target = *data++;
	u_char value = *data++;
	SynthState *state = SYNTH_STATE(env);
	Channel *channel = &state->channels[target & MIDI_CHANNEL_MASK];

	switch (status) {
	case sceCslMidiHsStatusEx1:
		switch (command) {
		case sceCslMidiHsCmdExpression:
			channel->next_expression = value;
			break;
		case sceCslMidiHsCmdPanpot:
			channel->next_pan = value;
			break;
		case sceCslMidiHsCmdPitchBend:
			channel->next_bend = value + (*data << 7);
			break;
		}
		break;
	case sceCslMidiHsStatusEx2: {
		u_char note = value;
		u_char id = *data++;

		value = *data++;
		if (target & sceCslMidiHsCtrlAllKey)
			note |= MIDI_HIGH_BIT;
		switch (command) {
		case sceCslMidiHsCmdNoteCtrl:
			note &= MIDI_DATA_MAX;
			if (value)
				note_on(env, channel, index, note, value, id);
			else
				note_off(channel, note, id);
			break;
		case sceCslMidiHsCmdExpression:
			set_note_expression(channel, note, id, value);
			break;
		case sceCslMidiHsCmdPanpot:
			set_note_pan(channel, note, id, value);
			break;
		case sceCslMidiHsCmdPitchBend:
			set_note_bend(channel, note, id, *data, value);
			break;
		}
		break;
	}
	}
}

/* Note-off carries only the note number in the sequencer output. */
static char has_second_byte[] = { 0, 1, 1, 1, 0, 0, 1 };

void process_midi(sceHSynEnv *env, u_int index, const u_char *cursor, const u_char *end)
{
	do {
		u_char status;

		while (!((status = *cursor++) & MIDI_HIGH_BIT)) {
			if (cursor >= end)
				return;
		}
		if (status < MIDI_SYSEX) {
			u_char first, second = 0;

			if (cursor >= end)
				break;
			first = *cursor++;
			if (has_second_byte[(status - MIDI_NOTE_OFF) >> 4]) {
				if (cursor >= end)
					break;
				second = *cursor++;
			}
			handle_message(env, index, status, first, second);
		} else if (status == MIDI_SYSEX) {
			const u_char *start = cursor;
			u_int length;

			if (cursor >= end)
				break;
			length = 0;
			while (*cursor++ != MIDI_END_SYSEX) {
				if (cursor >= end)
					return;
				length++;
			}
			handle_exclusive(env, start, length);
		} else {
			const u_char *data = cursor;
			int size = EX1_SIZE;

			if (status != sceCslMidiHsStatusEx1) {
				if (status != sceCslMidiHsStatusEx2)
					continue;
				size = EX2_SIZE;
			}
			cursor += size;
			if (cursor <= end)
				handle_extended(env, index, status, data);
		}
	} while (cursor < end);
}

void process_inputs(sceCslBuffCtx *buffers, int count)
{
	int i;

	for (i = 0; i * 2 + 1 < count; i++) {
		sceCslBuffCtx *pair = &buffers[i * 2];
		sceCslMidiStream *input = pair->buff;
		sceCslBuffCtx *settings = pair + 1;
		sceHSynEnv *env = settings->buff;
		const u_char *start = input->data;
		const u_char *end = input->data + input->validsize;

		if (start < end) {
			input->validsize = 0;
			switch (env->portMode) {
			case sceHSynModeHSyn:
				process_midi(settings->buff, i, start, end);
				break;
			case sceHSynModeSESyn:
				process_sesq(settings->buff, i, start, end);
				break;
			}
		}
	}
}

int sceHSyn_ATick(sceCslCtx *context)
{
	int core, pending, active;

	if (synth_last_voice != MIDI_UNSET && key_on_elapsed())
		synth_last_voice = MIDI_UNSET;
	for (core = 0; core < HSYN_CORES; core++) {
		u_int mask, keep = ~hsyn_masked_bits[core];

		/* Keep the hardware routing of voices owned by other clients. */
		synth_dry_mix_bits[core].left &= keep;
		synth_dry_mix_bits[core].right &= keep;
		wet_mix[core].left &= keep;
		wet_mix[core].right &= keep;
		mask = hsyn_masked_bits[core];
		if (mask) {
			synth_dry_mix_bits[core].left |= hsynSdGetSwitch(SD_S_VMIXL | core) & mask;
			synth_dry_mix_bits[core].right |= hsynSdGetSwitch(SD_S_VMIXR | core) & mask;
			wet_mix[core].left |= hsynSdGetSwitch(SD_S_VMIXEL | core) & mask;
			wet_mix[core].right |= hsynSdGetSwitch(SD_S_VMIXER | core) & mask;
		}
	}
	process_inputs(context->buffGrp->buffCtx, context->buffGrp->buffNum);
	pending = start_voices();
	active = update_voices();
	if (voice_status) {
		voice_status->pendingVoiceCount = pending;
		voice_status->workVoiceCount = active;
	}
	return sceHSynNoError;
}

#define CORE_SELECT 0x10
#define EFFECT_RESERVED 0xe0
#define EFFECT_MASK 0x0f

int sceHSyn_SetReservVoice(u_int *masks)
{
	int core;

	for (core = 0; core < HSYN_CORES; core++) {
		u_int mask = masks[core];
		VoiceList *free = &hsyn_free_list[core];
		VoiceList *masked = &synth_reserved_list[core];
		u_char *count = &hsyn_free_voice_counts[core];
		Voice *voice;

		hsyn_masked_bits[core] = mask;
		while ((voice = masked->next) != (Voice *)masked) {
			unlink_voice(voice);
			append_voice(voice, free);
			(*count)++;
		}
		for (voice = free->next; voice != (Voice *)free; voice = voice->core_link.next) {
			if (mask & (1 << voice->number)) {
				Voice *prev = voice->core_link.prev;

				unlink_voice(voice);
				prepend_voice(voice, masked);
				(*count)--;
				voice = prev;
			}
		}
	}
	return sceHSynNoError;
}

int get_environment(sceCslCtx *context, u_int index, sceHSynEnv **env, SynthState **state)
{
	if (context && (index = index * 2 + 1) < context->buffGrp->buffNum) {
		*env = context->buffGrp->buffCtx[index].buff;
		*state = SYNTH_STATE(*env);
		return 1;
	}
	return 0;
}

int sceHSyn_SetVolume(sceCslCtx *context, u_int index, u_short volume)
{
	sceHSynEnv *env;
	SynthState *state;

	if (!get_environment(context, index, &env, &state))
		return sceHSynError;
	state->volume = volume;
	return sceHSynNoError;
}

u_short sceHSyn_GetVolume(sceCslCtx *context, u_int index)
{
	sceHSynEnv *env;
	SynthState *state;

	if (!get_environment(context, index, &env, &state))
		return 0;
	return state->volume;
}

int sceHSyn_AllNoteOff(sceCslCtx *context, u_int index)
{
	sceHSynEnv *env;
	SynthState *state;
	int i;

	if (!get_environment(context, index, &env, &state))
		return sceHSynError;
	for (i = 0; i < MIDI_CHANNELS; i++)
		all_notes_off(&state->channels[i]);
	return sceHSynNoError;
}

int sceHSyn_AllSoundOff(sceCslCtx *context, u_int index)
{
	sceHSynEnv *env;
	SynthState *state;
	int i;

	if (!get_environment(context, index, &env, &state))
		return sceHSynError;
	for (i = 0; i < MIDI_CHANNELS; i++)
		all_sound_off(&state->channels[i]);
	return sceHSynNoError;
}

int sceHSyn_ResetAllControler(sceCslCtx *context, u_int index)
{
	sceHSynEnv *env;
	SynthState *state;
	int i;

	if (!get_environment(context, index, &env, &state))
		return sceHSynError;
	for (i = 0; i < MIDI_CHANNELS; i++)
		reset_controllers(&state->channels[i]);
	return sceHSynNoError;
}

static int effect_modes[EFFECT_MASK + 1] = { SD_REV_MODE_OFF, SD_REV_MODE_ROOM, SD_REV_MODE_STUDIO_A,
	SD_REV_MODE_STUDIO_B, SD_REV_MODE_STUDIO_C, SD_REV_MODE_HALL, SD_REV_MODE_SPACE, SD_REV_MODE_ECHO,
	SD_REV_MODE_DELAY, SD_REV_MODE_PIPE, SD_REV_MODE_MAX };

int sceHSyn_SetEffectAttr(sceHSyn_EffectAttr *settings)
{
	sceSdEffectAttr attr;
	int enabled;

	attr.core = settings->core;
	attr.depth_L = settings->depth_L;
	attr.depth_R = settings->depth_R;
	attr.delay = settings->delay;
	attr.feedback = settings->feedback;
	attr.mode = effect_modes[settings->mode & EFFECT_MASK];
	enabled = attr.mode != SD_REV_MODE_OFF;
	if (settings->mode & SCEHS_REV_MODE_CLEAR_WA)
		attr.mode |= SD_REV_MODE_CLEAR_WA;
	hsynSdSetEffectAttr(settings->core, &attr);
	hsynSdSetCoreAttr(settings->core | SD_C_EFFECT_ENABLE, enabled);
	hsynSdSetParam(settings->core | SD_P_EVOLL, settings->vol_l);
	hsynSdSetParam(settings->core | SD_P_EVOLR, settings->vol_r);
	return sceHSynNoError;
}

int sceHSyn_SetVoiceStatBuffer(sceHSyn_VoiceStat *buffer)
{
	voice_status = buffer;
	return sceHSynNoError;
}

void set_effect_type(u_char parameter, u_char value)
{
	sceSdEffectAttr attr;
	int core;

	if (value >= SD_REV_MODE_MAX || (parameter != 0 && parameter != CORE_SELECT))
		return;
	if (parameter & CORE_SELECT)
		core = 1;
	else
		core = 0;
	hsynSdGetEffectAttr(core, &attr);
	attr.mode = value | SD_REV_MODE_CLEAR_WA;
	hsynSdSetEffectAttr(core, &attr);
}

enum {
	EFFECT_DEPTH,
	EFFECT_NEGATIVE_DEPTH,
	EFFECT_DELAY,
	EFFECT_FEEDBACK
};

void set_effect_parameter(u_char parameter, u_char value)
{
	sceSdEffectAttr attr;
	int core;

	if (parameter & EFFECT_RESERVED)
		return;
	if (parameter & CORE_SELECT)
		core = 1;
	else
		core = 0;
	hsynSdGetEffectAttr(core, &attr);
	switch (parameter & EFFECT_MASK) {
	case EFFECT_DEPTH:
		attr.depth_L = attr.depth_R = value << 8;
		break;
	case EFFECT_NEGATIVE_DEPTH:
		attr.depth_L = attr.depth_R = -(value << 8);
		break;
	case EFFECT_DELAY:
		attr.delay = value;
		break;
	case EFFECT_FEEDBACK:
		attr.feedback = value;
		break;
	}
	hsynSdSetEffectAttr(core, &attr);
}

int sceHSyn_GetChStat(sceCslCtx *context, u_int index, sceHSynChStat *status)
{
	sceHSynEnv *env;
	SynthState *state;
	int i;

	if (!get_environment(context, index, &env, &state))
		return sceHSynError;
	for (i = 0; i < MIDI_CHANNELS; i++) {
		Channel *channel = &state->channels[i];
		u_char flags = 0;

		if (channel->active.next != CHANNEL_END(&channel->active))
			flags |= sceHSynChStat_KeyOn;
		if (channel->sustained.next != CHANNEL_END(&channel->sustained))
			flags |= sceHSynChStat_Hold;
		if (channel->released.next != CHANNEL_END(&channel->released))
			flags |= sceHSynChStat_KeyOff;
		status->ch[i] = flags;
	}
	return sceHSynNoError;
}

int sceHSyn_SetOutputMode(int value)
{
	switch (value) {
	case sceHSynOutputMode_Mono:
		hsyn_force_mono = 1;
		break;
	case sceHSynOutputMode_Stereo:
		hsyn_force_mono = 0;
		break;
	default:
		return sceHSynError;
	}
	return sceHSynNoError;
}

u_int read_quantity(const u_char **cursor)
{
	u_int value = 0;
	u_char byte;

	do {
		byte = *(*cursor)++;
		value = (value << 7) + (byte & MIDI_DATA_MAX);
	} while (byte & MIDI_HIGH_BIT);
	return value;
}

enum {
	LFO_PITCH,
	LFO_VOLUME
};

void ramp_volume(sceHSynEnv *env, u_int index, u_int duration, int source, u_char bank, u_char note, u_char velocity,
    u_int id)
{
	Voice *heads[2];
	int i;

	if (env->portMode != sceHSynModeSESyn)
		return;
	heads[0] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].active);
	heads[1] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id && voice->source == source && voice->bank_index == bank
			    && voice->note == note) {
				start_volume_ramp(voice, duration, velocity);
			}
		}
	}
}

void ramp_pan(sceHSynEnv *env, u_int index, u_int command, u_int duration, int source, u_char bank, u_char note,
    u_char repeats, short position, u_int extra, u_int id)
{
	Voice *heads[2];
	int i;

	if (env->portMode != sceHSynModeSESyn)
		return;
	heads[0] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].active);
	heads[1] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id && voice->source == source && voice->bank_index == bank
			    && voice->note == note) {
				start_pan_ramp(voice, command, duration, repeats, position, extra);
			}
		}
	}
}

void ramp_pitch(sceHSynEnv *env, u_int index, int command, u_int duration, int source, u_char bank, u_char note,
    u_short cents, u_int id)
{
	Voice *heads[2];
	int i;

	if (env->portMode != sceHSynModeSESyn)
		return;
	heads[0] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].active);
	heads[1] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id && voice->source == source && voice->bank_index == bank
			    && voice->note == note) {
				start_pitch_ramp(voice, duration, cents, command);
			}
		}
	}
}

void set_positive_depth(int target, sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_short value,
    u_int id)
{
	Voice *heads[2];
	int i;

	if (env->portMode != sceHSynModeSESyn)
		return;
	heads[0] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].active);
	heads[1] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id && voice->source == source && voice->bank_index == bank
			    && voice->note == note) {
				switch (target) {
				case LFO_PITCH:
					voice->pitch_depth[0] = value;
					break;
				case LFO_VOLUME:
					voice->volume_depth[0] = value;
					break;
				}
			}
		}
	}
}

void set_negative_depth(int target, sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_short value,
    u_int id)
{
	Voice *heads[2];
	int i;

	if (env->portMode != sceHSynModeSESyn)
		return;
	heads[0] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].active);
	heads[1] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id && voice->source == source && voice->bank_index == bank
			    && voice->note == note) {
				switch (target) {
				case LFO_PITCH:
					voice->pitch_depth[1] = value;
					break;
				case LFO_VOLUME:
					voice->volume_depth[1] = value;
					break;
				}
			}
		}
	}
}

void set_lfo_period(int target, sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_short value,
    u_int id)
{
	Voice *heads[2];
	int i;

	if (env->portMode != sceHSynModeSESyn)
		return;
	heads[0] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].active);
	heads[1] = CHANNEL_END(&SYNTH_STATE(env)->channels[0].released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id && voice->source == source && voice->bank_index == bank
			    && voice->note == note) {
				u_int period = value << TIME_FRAC_BITS;

				period += tick_period / 2;

				switch (target) {
				case LFO_PITCH:
					voice->pitch_lfo.increment = LFO_CYCLE
					    / (period
					        / tick_period); /* NOTE: bug: short periods can round to zero ticks. */
					break;
				case LFO_VOLUME:
					voice->volume_lfo.increment = LFO_CYCLE
					    / (period
					        / tick_period); /* NOTE: bug: short periods can round to zero ticks. */
					break;
				}
			}
		}
	}
}

#define SESQ_SYNC 0xfe
#define SESQ_NOTE 0x90
#define SESQ_UPDATE 0xa0
#define SESQ_RAMP 0xb0
#define SESQ_CONTROL 0xc0
#define SESQ_DEFAULT_PAN (-128)

enum {
	SESQ_VOLUME = 7,
	SESQ_PAN = 10,
	PITCH_RISE = 14,
	PITCH_POSITIVE = 0x10,
	PITCH_NEGATIVE,
	PITCH_PERIOD,
	VOLUME_POSITIVE = 0x20,
	VOLUME_NEGATIVE,
	VOLUME_PERIOD
};

/* Recognized control records whose payload is skipped. */
#define SESQ_SKIP_00 0x00
#define SESQ_SKIP_10 0x10
#define SESQ_SKIP_11 0x11
#define SESQ_SKIP_12 0x12
#define SESQ_SKIP_13 0x13
#define SESQ_SKIP_20 0x20
#define SESQ_SKIP_30 0x30
#define SESQ_SKIP_31 0x31

#define SESQ_STOP_MASKED 0x1e
#define SESQ_STOP_ID 0x1f

/* Only the two stop commands affect this synthesizer. Consume the payload
   of the other controls so the next sync byte is read at a command boundary. */
#define SKIP_BYTE(p) ((void)*(p)++)
#define SKIP_PAIR(p) (SKIP_BYTE(p), SKIP_BYTE(p))
#define SKIP_TRIPLE(p) (SKIP_PAIR(p), SKIP_BYTE(p))

void process_sesq(sceHSynEnv *env, u_int index, const u_char *cursor, const u_char *end)
{
	u_char format, status, command, bank, note, lo, hi;
	u_int id, duration, value, mask;
	int length;
	u_char source;
	u_char pitch_hi;
	char pan;
	u_short pitch;

	do {
		u_char sync = *cursor++;

		while (sync != SESQ_SYNC) {
			if (cursor >= end)
				return;
			sync = *cursor++;
		}
		if (cursor >= end)
			return;
		format = *cursor++;
		if (cursor + 5 >= end)
			return;
		id = cursor[0] | cursor[1] << 8 | cursor[2] << 16 | (u_int)cursor[3] << 24;
		cursor += 4;
		status = *cursor++;
		source = status & MIDI_CHANNEL_MASK;
		switch (status & MIDI_STATUS_MASK) {
		case SESQ_NOTE:
		case SESQ_UPDATE:
			length = format ? 6 : 5;
			if (cursor + length > end)
				break;
			bank = *cursor++;
			note = *cursor++;
			lo = *cursor++;
			pan = SESQ_DEFAULT_PAN;
			if (format)
				pan = *cursor++;
			hi = *cursor++;
			pitch_hi = *cursor++;
			pitch = (pitch_hi << 7) | hi;
			if ((status & MIDI_STATUS_MASK) == SESQ_NOTE)
				sesq_note_on(env, index, source, bank, note, lo, pan, pitch, id);
			else if (!lo)
				stop_sesq_note(env, index, source, bank, note, 0, id);
			else
				sesq_note_on(env, index, source, bank, note, lo, pan, pitch, id);
			break;
		case SESQ_RAMP:
			if (cursor + 3 >= end)
				break;
			bank = *cursor++;
			note = *cursor++;
			command = *cursor++;
			switch (command) {
			case ROTATE_RIGHT:
			case ROTATE_LEFT:
			case ROTATE_RIGHT_TO:
			case ROTATE_LEFT_TO:
				duration = read_quantity(&cursor);
				lo = *cursor++;
				hi = *cursor++;
				ramp_pan(env, index, command, duration, source, bank, note, lo, hi, 0, id);
				break;
			case STOP_ROTATION:
				ramp_pan(env, index, command, 0, source, bank, note, 0, 0, 0, id);
				break;
			case STOP_AT_POSITION:
				lo = *cursor++;
				SKIP_BYTE(cursor);
				ramp_pan(env, index, command, 0, source, bank, note, 0, lo, 0, id);
				break;
			case SESQ_VOLUME:
				duration = read_quantity(&cursor);
				lo = *cursor++;
				SKIP_BYTE(cursor);
				ramp_volume(env, index, duration, source, bank, note, lo, id);
				break;
			case SESQ_PAN:
				read_quantity(&cursor);
				SKIP_PAIR(cursor);
				break;
			case PAN_RIGHT_TO:
			case PAN_LEFT_TO:
				duration = read_quantity(&cursor);
				lo = *cursor++;
				SKIP_BYTE(cursor);
				ramp_pan(env, index, command, duration, source, bank, note, 0, lo, 0, id);
				break;
			case PITCH_RISE:
			case PITCH_FALL:
				duration = read_quantity(&cursor);
				lo = *cursor++;
				hi = *cursor++;
				ramp_pitch(env, index, command, duration, source, bank, note, (hi << 8) | lo, id);
				break;
			case PITCH_POSITIVE:
				lo = *cursor++;
				hi = *cursor++;
				set_positive_depth(LFO_PITCH, env, index, source, bank, note, (hi << 8) | lo, id);
				break;
			case PITCH_NEGATIVE:
				lo = *cursor++;
				hi = *cursor++;
				set_negative_depth(LFO_PITCH, env, index, source, bank, note, (hi << 8) | lo, id);
				break;
			case PITCH_PERIOD:
				duration = read_quantity(&cursor);
				set_lfo_period(LFO_PITCH, env, index, source, bank, note, duration, id);
				break;
			case VOLUME_POSITIVE:
				lo = *cursor++;
				hi = *cursor++;
				set_positive_depth(LFO_VOLUME, env, index, source, bank, note, (hi << 8) | lo, id);
				break;
			case VOLUME_NEGATIVE:
				lo = *cursor++;
				hi = *cursor++;
				set_negative_depth(LFO_VOLUME, env, index, source, bank, note, (hi << 8) | lo, id);
				break;
			case VOLUME_PERIOD:
				duration = read_quantity(&cursor);
				set_lfo_period(LFO_VOLUME, env, index, source, bank, note, duration, id);
				break;
			default:
				printf("SESQ: unknown command %02x\n", command);
				break;
			}
			break;
		case SESQ_CONTROL:
			command = *cursor++;
			switch (command) {
			case SESQ_SKIP_00:
				SKIP_TRIPLE(cursor);
				break;
			case SESQ_SKIP_10:
				SKIP_TRIPLE(cursor);
				SKIP_TRIPLE(cursor);
				break;
			case SESQ_SKIP_11:
				SKIP_TRIPLE(cursor);
				break;
			case SESQ_SKIP_12:
				SKIP_TRIPLE(cursor);
				break;
			case SESQ_SKIP_13:
				SKIP_PAIR(cursor);
				SKIP_PAIR(cursor);
				break;
			case SESQ_STOP_MASKED:
				bank = *cursor++;
				note = *cursor++;
				lo = *cursor++;
				hi = *cursor++;
				value = bank | note << 8 | lo << 16 | (u_int)hi << 24;
				bank = *cursor++;
				note = *cursor++;
				lo = *cursor++;
				hi = *cursor++;
				mask = bank | note << 8 | lo << 16 | (u_int)hi << 24;
				stop_matching_notes_in_env(env, id, value, mask);
				break;
			case SESQ_STOP_ID:
				stop_note_id_in_env(env, id);
				break;
			case SESQ_SKIP_20:
				SKIP_PAIR(cursor);
				break;
			case SESQ_SKIP_30:
				SKIP_PAIR(cursor);
				break;
			case SESQ_SKIP_31:
				read_quantity(&cursor);
				SKIP_PAIR(cursor);
				break;
			case MIDI_UNSET:
				break;
			}
			break;
		case MIDI_SYSEX:
			break;
		}
	} while (cursor < end);
}

int sceHSyn_SESetMaxVoices(u_char limit)
{
	if (limit > HSYN_VOICES)
		return sceHSynError;
	synth_sesq_voice_limit = limit;
	return sceHSynNoError;
}

int sceHSyn_SEAllNoteOff(sceCslCtx *context, u_int index)
{
	sceHSynEnv *env;
	SynthState *state;

	if (!get_environment(context, index, &env, &state) || env->portMode != sceHSynModeSESyn)
		return sceHSynError;
	stop_sesq_notes(&state->channels[0]);
	return sceHSynNoError;
}

int sceHSyn_SEAllSoundOff(sceCslCtx *context, u_int index)
{
	sceHSynEnv *env;
	SynthState *state;

	if (!get_environment(context, index, &env, &state) || env->portMode != sceHSynModeSESyn)
		return sceHSynError;
	silence_sesq(&state->channels[0]);
	return sceHSynNoError;
}

int sceHSyn_SERetrieveVoiceNumberByID(sceCslCtx *context, u_int index, u_int id, char *numbers, char limit)
{
	Voice *heads[HSYN_LISTS];
	sceHSynEnv *env;
	SynthState *state;
	int count, i;

	if (!get_environment(context, index, &env, &state) || env->portMode != sceHSynModeSESyn)
		return sceHSynError;
	count = 0;
	heads[0] = CHANNEL_END(&state->channels[0].active);
	heads[1] = CHANNEL_END(&state->channels[0].sustained);
	heads[2] = CHANNEL_END(&state->channels[0].released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->id == id) {
				numbers[count++] = voice->number + voice->core * VOICES_PER_CORE;
				if (count >= limit) /* NOTE: bug: a zero limit still allows the first write. */
					return count;
			}
		}
	}
	return count;
}

int sceHSyn_SERetrieveAllSEMsgIDs(sceCslCtx *context, u_int index, u_int *ids, int limit)
{
	Voice *heads[HSYN_LISTS];
	sceHSynEnv *env;
	SynthState *state;
	int count, i;

	if (!get_environment(context, index, &env, &state) || env->portMode != sceHSynModeSESyn)
		return sceHSynError;
	count = 0;
	heads[0] = CHANNEL_END(&state->channels[0].active);
	heads[1] = CHANNEL_END(&state->channels[0].sustained);
	heads[2] = CHANNEL_END(&state->channels[0].released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			int j;

			for (j = 0; j < count; j++)
				if (ids[j] == voice->id)
					break;
			if (j < count)
				continue;
			ids[count++] = voice->id;
			if (count >= limit) /* NOTE: bug: a zero limit still allows the first write. */
				return count;
		}
	}
	return count;
}

int sceHSyn_MSGetVoiceStateByID(sceCslCtx *context, u_int index, u_char id, u_char *status, char limit)
{
	Voice *heads[HSYN_LISTS];
	sceHSynEnv *env;
	SynthState *state;
	int count, i, j;

	if (!get_environment(context, index, &env, &state) || !voice_status || env->portMode != sceHSynModeHSyn)
		return sceHSynError;
	count = 0;
	for (j = 0; j < MIDI_CHANNELS; j++) {
		heads[0] = CHANNEL_END(&state->channels[j].active);
		heads[1] = CHANNEL_END(&state->channels[j].sustained);
		heads[2] = CHANNEL_END(&state->channels[j].released);
		for (i = 0; i < HSYN_LISTS; i++) {
			Voice *end = heads[i];
			Voice *voice;

			for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
				if (voice->id == id) {
					status[count++] = voice_status->voice_state[voice->core][voice->number];
					if (count >= limit) /* NOTE: bug: a zero limit still allows the first write. */
						return count;
				}
			}
		}
	}
	return count;
}

int sceHSyn_MSGetVoiceEnvelopeByID(sceCslCtx *context, u_int index, u_char id, u_short *levels, char limit)
{
	Voice *heads[HSYN_LISTS];
	sceHSynEnv *env;
	SynthState *state;
	int count, i, j;

	if (!get_environment(context, index, &env, &state) || !voice_status || env->portMode != sceHSynModeHSyn)
		return sceHSynError;
	count = 0;
	for (j = 0; j < MIDI_CHANNELS; j++) {
		heads[0] = CHANNEL_END(&state->channels[j].active);
		heads[1] = CHANNEL_END(&state->channels[j].sustained);
		heads[2] = CHANNEL_END(&state->channels[j].released);
		for (i = 0; i < HSYN_LISTS; i++) {
			Voice *end = heads[i];
			Voice *voice;

			for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
				if (voice->id == id) {
					levels[count++] = voice_status->voice_env[voice->core][voice->number];
					if (count >= limit) /* NOTE: bug: a zero limit still allows the first write. */
						return count;
				}
			}
		}
	}
	return count;
}
