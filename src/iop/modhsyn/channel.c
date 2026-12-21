/* modhsyn: MIDI channel state, instruments and controller changes. */

#include "hsyn.h"

#define PORTAMENTO_UNIT_MS 20

void init_channel(Channel *channel, sceHSynEnv *env)
{
	channel->active.next = channel->active.prev = CHANNEL_END(&channel->active);
	channel->sustained.next = channel->sustained.prev = CHANNEL_END(&channel->sustained);
	channel->released.next = channel->released.prev = CHANNEL_END(&channel->released);
	channel->program = NULL;
	channel->env = env;
	channel->bank = NULL;
	channel->sustain = 0;
	channel->pitch_bend = 0;
	channel->portamento_time = 0;
	channel->next_bend = -1;
	channel->bank_index = 0;
	channel->volume = MIDI_UNITY;
	channel->expression = MIDI_UNITY;
	channel->breath = 0;
	channel->next_expression = MIDI_UNSET;
	channel->next_pan = -1;
	channel->modulation = 0;
	channel->pan = 0;
	channel->portamento = MIDI_UNSET;
	channel->nrpn = channel->parameter = channel->value = MIDI_UNSET;
}

void select_program(SynthState *state, Channel *channel, u_char number)
{
	const sceHardSynthProgramParam *program = NULL;
	SoundBank *bank = NULL;

	if (channel->bank_index < HSYN_BANKS) {
		const sceHardSynthProgramChunk *table;

		bank = &state->banks[channel->bank_index];
		table = bank->programs;
		if (table && number <= table->maxProgramNumber && table->programOffsetAddr[number] != -1) {
			program = (const sceHardSynthProgramParam *)((const u_char *)table
			    + table->programOffsetAddr[number]);
			if (!program->nSplit)
				program = NULL;
		}
	}
	channel->program = program;
	channel->bank = program ? bank : NULL;
}

void set_pitch_bend(Channel *channel, u_char msb, u_char lsb)
{
	short bend = (msb << 7) + lsb - BEND_CENTER;
	Voice *heads[HSYN_LISTS];
	int i;

	if (channel->pitch_bend == bend)
		return;
	channel->pitch_bend = bend;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			bend_voice(voice, bend);
		}
	}
}

void update_channel_volume(Channel *channel, int expression_changed)
{
	Voice *heads[HSYN_LISTS];
	int i;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			if (expression_changed)
				voice->expression = channel->expression;
			update_voice_volume(voice);
		}
	}
}

void set_volume(Channel *channel, u_char value)
{
	u_char level = value * MIDI_UNITY / MIDI_DATA_MAX;

	if (channel->volume == level)
		return;
	channel->volume = level;
	update_channel_volume(channel, 0);
}

void set_expression(Channel *channel, u_char value)
{
	u_char level = value * MIDI_UNITY / MIDI_DATA_MAX;

	if (channel->expression == level)
		return;
	channel->expression = level;
	update_channel_volume(channel, 1);
}

void set_breath(Channel *channel, u_char value)
{
	u_short level = value * MIDI_UNITY / MIDI_DATA_MAX;
	Voice *heads[HSYN_LISTS];
	int i;

	if (channel->breath == level)
		return;
	channel->breath = level;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			set_voice_breath(voice, level);
		}
	}
}

void set_modulation(Channel *channel, u_char value)
{
	u_short level = value * MIDI_UNITY / MIDI_DATA_MAX;
	Voice *heads[HSYN_LISTS];
	int i;

	if (channel->modulation == level)
		return;
	channel->modulation = level;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			set_voice_modulation(voice, level);
		}
	}
}

void set_portamento_time(Channel *channel, u_char value)
{
	channel->portamento_time = value * PORTAMENTO_UNIT_MS;
}

void set_portamento(Channel *channel, u_char value)
{
	if (value) {
		if (channel->portamento == MIDI_UNSET)
			channel->portamento_note = channel->portamento = MIDI_UNITY;
	} else {
		channel->portamento = MIDI_UNSET;
	}
}

void set_portamento_note(Channel *channel, u_char note)
{
	channel->portamento_note = note;
}

void set_pan(Channel *channel, u_char value)
{
	char pan = value - MIDI_PAN_CENTER;
	Voice *heads[HSYN_LISTS];
	int i;

	if (pan < -PAN_LIMIT)
		pan = -PAN_LIMIT;
	if (channel->pan == pan)
		return;
	channel->pan = pan;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			set_voice_pan(voice, pan);
		}
	}
}

void set_note_pan(Channel *channel, u_char note, u_int id, u_char value)
{
	char pan = value - MIDI_PAN_CENTER;
	Voice *heads[HSYN_LISTS];
	int i;

	if (pan < -PAN_LIMIT)
		pan = -PAN_LIMIT;
	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			if ((id == sceCslMidiHsKIdAll || voice->id == id)
			    && ((note & MIDI_HIGH_BIT) || voice->note == note)) {
				set_voice_pan(voice, pan);
			}
		}
	}
}

void set_note_expression(Channel *channel, u_char note, u_int id, u_char value)
{
	Voice *heads[HSYN_LISTS];
	int i;

	value = value * MIDI_UNITY / MIDI_DATA_MAX;
	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			if ((id == sceCslMidiHsKIdAll || voice->id == id)
			    && ((note & MIDI_HIGH_BIT) || voice->note == note)) {
				voice->expression = value;
				update_voice_volume(voice);
			}
		}
	}
}

void set_note_bend(Channel *channel, u_char note, u_int id, u_char msb, u_char lsb)
{
	short bend = (msb << 7) + lsb - BEND_CENTER;
	Voice *heads[HSYN_LISTS];
	int i;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			if ((id == sceCslMidiHsKIdAll || voice->id == id)
			    && ((note & MIDI_HIGH_BIT) || voice->note == note)) {
				bend_voice(voice, bend);
			}
		}
	}
}
