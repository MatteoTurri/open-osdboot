/* modmidi: Track selection, playback and seeking. */

#include "midi.h"

/* Replays the controllers saved while seeking before sending new notes. */
void restore_channels(sceMidiEnv *env, sceCslBuffGrp *outputs)
{
	Playback *playback = PLAYBACK(env);
	u_int channel;

	for (channel = 0; channel < MIDI_CHANNELS; channel++) {
		if (!(playback->channels[channel].bank & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_BANK, playback->channels[channel].bank);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].program & MIDI_HIGH_BIT)) {
			u_int message = (MIDI_PROGRAM | (playback->channels[channel].program << 8));
			send_message(env, playback, outputs, channel | message, 2);
		}
		if (!(playback->channels[channel].modulation & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_MODULATION, playback->channels[channel].modulation);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].breath & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_BREATH, playback->channels[channel].breath);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].portamento_time & MIDI_HIGH_BIT)) {
			u_int message =
			    CONTROL_MESSAGE(CC_PORTAMENTO_TIME, playback->channels[channel].portamento_time);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].volume & MIDI_HIGH_BIT)) {
			playback->channel_volume[channel] = playback->channels[channel].volume;
			send_volume(env, playback, outputs,
			    channel); /* NOTE: bug: skipped when restarting before inPlay is set. */
		}
		if (!(playback->channels[channel].pan & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_PAN, playback->channels[channel].pan);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].expression & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_EXPRESSION, playback->channels[channel].expression);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].sustain & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_SUSTAIN, playback->channels[channel].sustain);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].portamento & MIDI_HIGH_BIT)) {
			u_int message = CONTROL_MESSAGE(CC_PORTAMENTO, playback->channels[channel].portamento);
			send_message(env, playback, outputs, channel | message, 3);
		}
		if (!(playback->channels[channel].pitch_bend & MIDI_PITCH_HIGH_BITS)) {
			u_int message = (MIDI_PITCH | (playback->channels[channel].pitch_bend << 8));
			send_message(env, playback, outputs, channel | message, 3);
		}
	}
}

int sceMidi_MidiPlaySwitch(sceCslCtx *context, u_int index, int mode)
{
	sceCslBuffGrp *inputs, *outputs;
	sceMidiEnv *env;

	if (!context)
		return sceMidiError;
	inputs = context->buffGrp;
	index = index * 2 + 1;
	if (index >= inputs->buffNum)
		return sceMidiError;
	env = inputs->buffCtx[index].buff;
	outputs = inputs + 1;
	switch (mode) {
	case sceMidi_MidiPlayStart:
		if ((env->status & (sceMidiStat_ready | sceMidiStat_dataEnd)) != sceMidiStat_ready
		    || env->midiNum == sceMidiEnv_NoMidiNum)
			return sceMidiError;
		restore_channels(env, outputs);
		env->status |= sceMidiStat_inPlay;
		break;
	case sceMidi_MidiPlayStop:
		if (env->status & sceMidiStat_inPlay) {
			silence_track(env, outputs);
			env->status &= ~sceMidiStat_inPlay;
		}
		break;
	}
	return sceMidiNoError;
}

int rewind_track(sceMidiEnv *env)
{
	Playback *playback = PLAYBACK(env);
	int i;

	env->position = 0;
	playback->cursor = playback->start;
	playback->tick = 0;
	playback->elapsed = 0;
	playback->tick_period = 0;
	playback->status = 0;
	playback->skip_delta = 0;
	playback->nrpn = playback->loop_id = MIDI_UNSET;
	for (i = 0; i < MIDI_CHANNELS; i++) {
		playback->channel_volume[i] = MIDI_DATA_MAX;
		playback->channels[i].program = MIDI_UNSET;
		playback->channels[i].bank = MIDI_UNSET;
		playback->channels[i].modulation = MIDI_UNSET;
		playback->channels[i].breath = MIDI_UNSET;
		playback->channels[i].portamento_time = MIDI_UNSET;
		playback->channels[i].volume = MIDI_UNSET;
		playback->channels[i].pan = MIDI_UNSET;
		playback->channels[i].expression = MIDI_UNSET;
		playback->channels[i].sustain = MIDI_UNSET;
		playback->channels[i].portamento = MIDI_UNSET;
		playback->channels[i].pitch_bend = MIDI_PITCH_UNSET;
	}
	update_tick_period(playback);
	read_delta(playback);
	return 1;
}

int sceMidi_SelectMidi(sceCslCtx *context, u_int index, u_int track)
{
	sceMidiEnv *env;
	Playback *playback;
	const sceSeqMidiChunk *table;
	const sceSeqMidiDataBlock *header;
	int i;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	table = playback->midi;
	if (env->status & sceMidiStat_inPlay)
		sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStop);
	env->status &= ~(sceMidiStat_inPlay | sceMidiStat_dataEnd);
	env->midiNum = sceMidiEnv_NoMidiNum;
	if (!(env->status & sceMidiStat_ready) || !table || track > table->maxMidiNumber)
		return sceMidiError;
	header = (const sceSeqMidiDataBlock *)((const u_char *)table + table->midiOffsetAddr[track]);
	playback->messages = header->compBlock;
	if (playback->messages->compOption != SCESQ_COMP_KEYON2POLY || !playback->messages->compTableSize
	    || header->sequenceDataOffset < sizeof(sceSeqMidiDataBlock) + sizeof(sceSeqMidiCompBlock))
		playback->messages = NULL;
	for (i = 0; i < MIDI_LOOPS; i++) {
		playback->loops[i].id = MIDI_UNSET;
		playback->loops[i].count = MIDI_UNSET;
	}
	playback->start = (u_char *)header + header->sequenceDataOffset;
	playback->ticks_per_quarter = header->Division;
	playback->usec_per_quarter = USEC_PER_MINUTE / MIDI_DEFAULT_TEMPO;
	playback->tempo_scale = sceMidi_RelativeTempoNoEffect;
	if (!rewind_track(env))
		return sceMidiError;
	env->midiNum = track;
	return sceMidiNoError;
}

int sceMidi_MidiSetLocation(sceCslCtx *context, u_int index, u_int position)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	if (position < env->position && !rewind_track(env))
		return sceMidiError;
	while (env->position < position) {
		if (env->status & sceMidiStat_dataEnd)
			return sceMidiError;
		if (playback->tick >= position) {
			env->position = position;
			break;
		}
		env->position = playback->tick;
		if (!process_events(env, playback, NULL))
			break;
	}
	return env->position == position ? sceMidiNoError : sceMidiError;
}
