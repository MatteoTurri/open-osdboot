/* modmidi: Channel volume and absolute and relative tempo controls. */

#include "midi.h"

void send_volume(sceMidiEnv *env, Playback *playback, sceCslBuffGrp *outputs, u_int channel)
{
	if (env->status & sceMidiStat_inPlay) {
		u_int message = CONTROL_MESSAGE(CC_VOLUME, channel_volume(playback, channel));
		send_message(env, playback, outputs, channel | message, 3);
	}
}

int sceMidi_MidiSetVolume(sceCslCtx *context, u_int index, u_char channel, u_char scale)
{
	sceMidiEnv *env;
	Playback *playback;
	sceCslBuffGrp *outputs;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	outputs = context->buffGrp + 1;
	if (channel < MIDI_CHANNELS) {
		playback->channel_scale[channel] = scale;
		send_volume(env, playback, outputs, channel);
	} else if (channel == sceMidi_MidiSetVolume_MasterVol) {
		playback->volume = scale;
		if (env->status & sceMidiStat_inPlay)
			for (channel = 0; channel < MIDI_CHANNELS; channel++)
				send_volume(env, playback, outputs, channel);
	} else {
		return sceMidiError;
	}
	return sceMidiNoError;
}

static inline void set_channel_volume(Playback *playback, u_char channel, u_char volume)
{
	playback->channel_volume[channel] = volume;
	playback->channels[channel].volume = volume;
}

int sceMidi_MidiVolumeChange(sceCslCtx *context, u_int index, u_char channel, u_char volume)
{
	sceMidiEnv *env;
	Playback *playback;
	sceCslBuffGrp *outputs;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	outputs = context->buffGrp + 1;
	if (volume > MIDI_DATA_MAX)
		volume = MIDI_DATA_MAX;
	if (channel < MIDI_CHANNELS) {
		set_channel_volume(playback, channel, volume);
		send_volume(env, playback, outputs, channel);
	} else if (channel == sceMidi_MidiVolumeChange_AllMIDIChannel) {
		for (channel = 0; channel < MIDI_CHANNELS; channel++) {
			set_channel_volume(playback, channel, volume);
			send_volume(env, playback, outputs, channel);
		}
	} else {
		return sceMidiError;
	}
	return sceMidiNoError;
}

int sceMidi_MidiSetAbsoluteTempo(sceCslCtx *context, u_int index, u_char bpm)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	playback->usec_per_quarter = USEC_PER_MINUTE / bpm; /* NOTE: bug: bpm can be zero. */
	update_tick_period(playback);
	return sceMidiNoError;
}

u_char sceMidi_MidiGetAbsoluteTempo(sceCslCtx *context, u_int index)
{
	sceMidiEnv *env;
	Playback *playback;
	u_int bpm;

	if (!get_environment(context, index, &env, &playback) || env->midiNum == sceMidiEnv_NoMidiNum)
		return 0;
	if (!playback->usec_per_quarter)
		return 0;
	bpm = USEC_PER_MINUTE / playback->usec_per_quarter;
	if (bpm < sceMidi_MidiMinTempo)
		bpm = sceMidi_MidiMinTempo;
	else if (bpm > sceMidi_MidiMaxTempo)
		bpm = sceMidi_MidiMaxTempo;
	return bpm;
}

int sceMidi_MidiSetRelativeTempo(sceCslCtx *context, u_int index, u_short scale)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	playback->tempo_scale = scale;
	update_tick_period(playback);
	return sceMidiNoError;
}

u_short sceMidi_MidiGetRelativeTempo(sceCslCtx *context, u_int index)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback) || env->midiNum == sceMidiEnv_NoMidiNum)
		return 0;
	return playback->tempo_scale;
}

void broadcast(sceCslCtx *context, u_int index, u_int message, u_int size)
{
	sceMidiEnv *env = context->buffGrp->buffCtx[(index << 1) | 1].buff;
	Playback *playback = PLAYBACK(env);
	sceCslBuffGrp *outputs = context->buffGrp + 1;
	u_int channel;

	message &= MIDI_BROADCAST_MASK;
	for (channel = 0; channel < MIDI_CHANNELS; channel++)
		send_message(env, playback, outputs, message | channel, size);
}
