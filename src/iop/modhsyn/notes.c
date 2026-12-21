/* modhsyn: Voice allocation and note control for MIDI and sound effects. */

#include <thbase.h>
#include "hsyn.h"
#include "sound.h"

void free_sesq_voice(Voice *voice);
void cancel_sesq_voice(Voice *voice);

#define USEC_PER_SECOND 1000000
#define LEVEL_UNSET 0xffff
#define KEY_WAIT_US 20

u_int key_seconds, synth_last_key_on_usec;

int key_on_elapsed(void)
{
	SysClock clock;
	u_int seconds, usec;

	GetSystemTime(&clock);
	SysClock2USec(&clock, &seconds, &usec);
	if (seconds == key_seconds)
		usec -= synth_last_key_on_usec;
	else if (--seconds != key_seconds) /* NOTE: bug: a one-second rollover bypasses the elapsed time check. */
		usec += USEC_PER_SECOND - synth_last_key_on_usec;
	else
		return 1;
	return (int)usec > KEY_WAIT_US;
}

static inline void mark_release(Voice *voice)
{
	if (voice_status) {
		u_char *status = &voice_status->voice_state[voice->core][voice->number];

		*status = (*status & ~VOICE_STAT_STATE) | sceHSyn_VoiceStat_KeyOff;
	}
}

static inline void drop_voice_count(Voice *voice)
{
	SynthState *state = voice->state;

	if (state->voice_count)
		state->voice_count--;
	if (voice->input_mode == sceHSynModeHSyn) {
		if (midi_voices)
			midi_voices--;
	} else if (voice->input_mode == sceHSynModeSESyn) {
		if (sesq_voices)
			sesq_voices--;
	}
}

static inline void return_voice(Voice *voice)
{
	voice->flags = 0;
	drop_voice_count(voice);
	unlink_voice(voice);
	hsyn_free_voice_counts[voice->core]++;
	prepend_voice(voice, &hsyn_free_list[voice->core]);
	if (voice_status) {
		u_char *status = &voice_status->voice_state[voice->core][voice->number];

		*status &= ~VOICE_STAT_STATE;
	}
	voice->id = MIDI_UNSET;
	voice->input_mode = sceHSynModeNone;
	voice->source = MIDI_UNSET;
}

void note_off(Channel *channel, u_char note, u_int id)
{
	Voice *end;
	Voice *voice;

	if (channel->portamento <= MIDI_UNITY)
		channel->portamento = note;
	end = CHANNEL_END(&channel->active);
	for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
		if (voice->note == note && (voice->id == id || id == MIDI_UNSET)) {
			Voice *next = voice->channel_link.next;

			unlink_channel_voice(voice);
			voice->flags &= ~VOICE_HOLD_MASK;
			if (channel->sustain) {
				voice->flags |= VOICE_SUSTAIN;
				prepend_channel_voice(voice, &channel->sustained);
			} else if (voice->flags & VOICE_PENDING) {
				cancel_pending(voice);
			} else {
				release_lfo(&voice->pitch_lfo);
				release_lfo(&voice->volume_lfo);
				key_off[voice->core] |= 1 << voice->number;
				prepend_channel_voice(voice, &channel->released);
				mark_release(voice);
			}
			voice = next;
		}
	}
}

void cancel_pending(Voice *voice)
{
	return_voice(voice);
}

void set_sustain(Channel *channel, u_char value)
{
	if (value) {
		channel->sustain = value;
	} else if (channel->sustain) {
		Voice *end;
		Voice *voice;

		channel->sustain = value;
		end = CHANNEL_END(&channel->sustained);
		while ((voice = end->channel_link.next) != end) {
			unlink_channel_voice(voice);
			if (voice->flags & VOICE_PENDING) {
				cancel_pending(voice);
			} else {
				release_lfo(&voice->pitch_lfo);
				release_lfo(&voice->volume_lfo);
				key_off[voice->core] |= 1 << voice->number;
				prepend_channel_voice(voice, &channel->released);
				voice->flags &= ~VOICE_HOLD_MASK;
				mark_release(voice);
			}
		}
	}
}

void all_notes_off(Channel *channel)
{
	Voice *heads[2];
	int i;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		while ((voice = end->channel_link.prev) != end) {
			unlink_channel_voice(voice);
			if (voice->flags & VOICE_PENDING) {
				cancel_pending(voice);
			} else {
				voice->flags &= ~VOICE_HOLD_MASK;
				key_off[voice->core] |= 1 << voice->number;
				prepend_channel_voice(voice, &channel->released);
				mark_release(voice);
			}
		}
	}
}

void all_sound_off(Channel *channel)
{
	Voice *heads[HSYN_LISTS];
	int i;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		while ((voice = end->channel_link.prev) != end) {
			key_off[voice->core] |= 1 << voice->number;
			hsynSdSetParam(SD_VP_ADSR2 | SD_VOICE(voice->core, voice->number), FAST_RELEASE);
			free_voice(voice);
		}
	}
}

void free_voice(Voice *voice)
{
	unlink_channel_voice(voice);
	return_voice(voice);
	voice->pitch_ramp.state = RAMP_IDLE;
	voice->volume_ramp.state = RAMP_IDLE;
	voice->pan_ramp.state = RAMP_IDLE;
}

int steal_channel_voice(SynthState *state, u_short priority)
{
	int i;
	Voice *candidate = NULL;
	Channel *channel;

	for (i = 0; i < MIDI_CHANNELS; i++) {
		Voice *end;
		Voice *voice;

		channel = &state->channels[i];
		end = CHANNEL_END(&channel->released);

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			if (voice->priority <= priority) {
				candidate = voice;
				priority = voice->priority;
			}
		}
	}
	if (!candidate) {
		for (i = 0; i < MIDI_CHANNELS; i++) {
			Voice *end;
			Voice *voice;

			channel = &state->channels[i];
			end = CHANNEL_END(&channel->active);

			for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
				if (voice->priority <= priority) {
					candidate = voice;
					priority = voice->priority;
				}
			}

			end = CHANNEL_END(&channel->sustained);

			for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
				if (voice->priority <= priority) {
					candidate = voice;
					priority = voice->priority;
				}
			}
		}
	}
	if (candidate) {
		key_off[candidate->core] |= 1 << candidate->number;
		hsynSdSetParam(SD_VP_ADSR2 | SD_VOICE(candidate->core, candidate->number), FAST_RELEASE);
		free_voice(candidate);
		return 1;
	}
	return 0;
}

void note_on(sceHSynEnv *env, Channel *channel, u_int index, u_char note, u_char velocity, u_int id)
{
	SynthState *state = SYNTH_STATE(env);
	const sceHardSynthProgramParam *program;
	const sceHardSynthSampleSetChunk *sets;
	const sceHardSynthSampleChunk *samples;
	const sceHardSynthVagInfoChunk *vags;
	const sceHardSynthSplitBlock *split;
	SoundBank *bank;
	int remaining, i, played;
	const sceHardSynthSampleSetParam *set;
	const sceHardSynthSampleParam *sample;
	const sceHardSynthVagParam *vag;
	Voice *voice;
	u_short priority;

	program = channel->program;
	bank = channel->bank;
	if (!program)
		return;
	played = 0;
	remaining = program->nSplit;
	split = (const sceHardSynthSplitBlock *)((const u_char *)program + program->splitBlockAddr);
	sets = bank->sets;
	samples = bank->samples;
	vags = bank->vags;
	for (; remaining > 0; remaining--, split++) {
		if (note < (split->splitRangeLow & ~SCEHD_CROSSFADE)
		    || note > (split->splitRangeHigh & ~SCEHD_CROSSFADE))
			continue;
		if (split->sampleSetIndex > sets->maxSampleSetNumber)
			continue;
		set = (const sceHardSynthSampleSetParam *)((const u_char *)sets
		    + sets->sampleSetOffsetAddr[split->sampleSetIndex]);
		if (velocity < set->velLimitLow || velocity > set->velLimitHigh)
			continue;
		for (i = 0; i < set->nSample; i++) {
			if (set->sampleIndex[i] > samples->maxSampleNumber)
				continue;
			sample = (const sceHardSynthSampleParam *)((const u_char *)samples
			    + samples->sampleOffsetAddr[set->sampleIndex[i]]);
			if (velocity < (sample->velRangeLow & ~SCEHD_CROSSFADE)
			    || velocity > (sample->velRangeHigh & ~SCEHD_CROSSFADE))
				continue;
			vag = NULL;
			if (sample->VagIndex <= vags->maxVagInfoNumber) {
				vag = (const sceHardSynthVagParam *)((const u_char *)vags
				    + vags->vagInfoOffsetAddr[sample->VagIndex]);
				if (vag->vagOffsetAddr == -1)
					continue;
			}
			if (sample->sampleGroup)
				stop_group(channel, sample->sampleGroup);
			priority = sample->samplePriority + env->priority;
			if (state->voice_count >= env->maxPolyphony && !steal_channel_voice(state, priority))
				return;
			voice = take_free_voice(sample->sampleSpuAttr);
			if (!voice && scan_voices) {
				scan_voices = 0;
				if (reap_voices())
					voice = take_free_voice(sample->sampleSpuAttr);
			}
			if (!voice)
				voice = steal_active(priority, sample->sampleSpuAttr);
			if (!voice)
				voice = steal_pending(priority, sample->sampleSpuAttr);
			if (!voice)
				continue;

			voice->flags = VOICE_PENDING | VOICE_KEY_ON;
			voice->state = state;
			voice->channel = channel;
			voice->instrument.program = program;
			voice->split = split;
			voice->sample = sample;
			voice->vag = vag;
			voice->body = bank->body;
			voice->level = 0;
			voice->glide = 0;
			voice->priority = priority;
			voice->note = note;
			voice->id = id;
			voice->velocity = velocity;
			voice->pitch_override = 0;
			voice->group = sample->sampleGroup;
			voice->curve = set->velCurve;
			voice->detune = channel->next_bend;
			voice->expression_override = channel->next_expression;
			voice->pan_override = channel->next_pan;
			voice->input_mode = sceHSynModeHSyn;
			voice->wave_type = env->waveType;
			reset_pitch_ramp(voice);
			reset_volume_ramp(voice);
			reset_pan_ramp(voice);
			state->voice_count++;
			midi_voices++;
			prepend_channel_voice(voice, &channel->active);
			played = 1;
			if (!(channel->portamento & MIDI_HIGH_BIT) && channel->portamento_time)
				start_glide(voice);
			prepare_voice(voice);
			prepend_voice(voice, &hsyn_pending_list[voice->core]);
			if (voice_status)
				voice_status->voice_state[voice->core][voice->number] =
				    VOICE_STAT_VALID | sceHSyn_VoiceStat_Pending | (char)index;
		}
	}
	if (played) {
		channel->next_bend = -1;
		channel->next_expression = MIDI_UNSET;
		channel->next_pan = -1;
	}
}

Voice *take_free_voice(u_char flags)
{
	int core;
	Voice *voice;

	switch (flags & VOICE_CORE_MASK) {
	case SCEHD_SPU_CORE_0:
		core = 0;
		break;
	case SCEHD_SPU_CORE_1:
		core = 1;
		break;
	default:
		core = hsyn_free_voice_counts[0] < hsyn_free_voice_counts[1];
		break;
	}
	if (!hsyn_free_voice_counts[core])
		return NULL;
	hsyn_free_voice_counts[core]--;
	voice = hsyn_free_list[core].prev;
	unlink_voice(voice);
	return voice;
}

static u_char core_flags[HSYN_CORES] = { SCEHD_SPU_CORE_0, SCEHD_SPU_CORE_1 };

static inline void recycle_voice(Voice *voice)
{
	drop_voice_count(voice);
	unlink_channel_voice(voice);
	unlink_voice(voice);
	voice->flags = 0;
	voice->id = MIDI_UNSET;
	voice->input_mode = sceHSynModeNone;
	voice->source = MIDI_UNSET;
}

Voice *steal_active(u_short priority, u_char flags)
{
	int core = HSYN_CORES - 1;
	Voice *candidate = NULL;
	u_short best_hold = VOICE_HOLD_MASK;
	u_int best_level = LEVEL_UNSET;
	u_short best_priority = priority;

	if (!(flags & VOICE_CORE_MASK))
		flags = VOICE_CORE_MASK;
	for (; core != -1; core--) {
		VoiceList *head;
		Voice *voice;

		if (!(flags & core_flags[core]))
			continue;
		head = &hsyn_active_list[core];
		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			u_short hold = voice->flags & VOICE_HOLD_MASK;

			if (voice->input_mode != sceHSynModeHSyn)
				continue;
			if (hold < best_hold) {
				if (priority >= voice->priority) {
					best_priority = voice->priority;
					best_hold = hold;
					best_level = voice->level;
					candidate = voice;
				}
			} else if (hold == best_hold) {
				if (voice->priority == best_priority) {
					if (voice->level < best_level) {
						best_level = voice->level;
						candidate = voice;
					}
				} else if (voice->priority < best_priority) {
					best_priority = voice->priority;
					best_level = voice->level;
					candidate = voice;
				}
			}
		}
	}
	if (candidate) {
		key_off[candidate->core] |= 1 << candidate->number;
		recycle_voice(candidate);
	}
	return candidate;
}

Voice *steal_pending(u_short priority, u_char flags)
{
	int core = HSYN_CORES - 1;
	Voice *candidate = NULL;

	priority++;
	if (!(flags & VOICE_CORE_MASK))
		flags = VOICE_CORE_MASK;
	for (; core != -1; core--) {
		VoiceList *head;
		Voice *voice;

		if (!(flags & core_flags[core]))
			continue;
		head = &hsyn_pending_list[core];
		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			if (voice->input_mode == sceHSynModeHSyn && voice->priority < priority) {
				priority = voice->priority;
				candidate = voice;
			}
		}
	}
	if (candidate)
		recycle_voice(candidate);
	return candidate;
}

void stop_group(Channel *channel, u_char group)
{
	Voice *heads[HSYN_LISTS];
	int i;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->sustained);
	heads[2] = CHANNEL_END(&channel->released);
	for (i = 0; i < HSYN_LISTS; i++) {
		Voice *end = heads[i];
		Voice *voice;

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
			if (voice->group == group) {
				Voice *next = voice->channel_link.next;

				if (voice->flags & VOICE_PENDING) {
					unlink_channel_voice(voice);
					cancel_pending(voice);
				} else {
					if (i < 2)
						key_off[voice->core] |= 1 << voice->number;
					hsynSdSetParam(SD_VP_ADSR2 | SD_VOICE(voice->core, voice->number),
					    FAST_RELEASE);
					free_voice(voice);
				}
				voice = next;
			}
		}
	}
}

Voice *stop_sesq_voice(Voice *voice, int send_key_off)
{
	Voice *next = voice->channel_link.next;

	if (voice->flags & VOICE_PENDING) {
		unlink_channel_voice(voice);
		cancel_sesq_voice(voice);
	} else {
		if (send_key_off == 1)
			key_off[voice->core] |= 1 << voice->number;
		hsynSdSetParam(SD_VP_ADSR2 | SD_VOICE(voice->core, voice->number), FAST_RELEASE);
		free_sesq_voice(voice);
	}
	return next;
}

void stop_sesq_note(sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_int velocity, u_int id)
{
	Channel *channel = &SYNTH_STATE(env)->channels[0];
	Voice *end = CHANNEL_END(&channel->active);
	Voice *voice;

	for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
		if ((voice->id == id || id == MIDI_UNSET) && voice->source == source && voice->bank_index == bank
		    && voice->note == note) {
			Voice *next = voice->channel_link.next;

			unlink_channel_voice(voice);
			voice->flags &= ~VOICE_HOLD_MASK;
			if (voice->flags & VOICE_PENDING) {
				cancel_sesq_voice(voice);
			} else {
				release_lfo(&voice->pitch_lfo);
				release_lfo(&voice->volume_lfo);
				key_off[voice->core] |= 1 << voice->number;
				prepend_channel_voice(voice, &channel->released);
				mark_release(voice);
			}
			voice = next;
		}
	}
}

void cancel_sesq_voice(Voice *voice)
{
	cancel_pending(voice);
}

void stop_sesq_notes(Channel *channel)
{
	Voice *end = CHANNEL_END(&channel->active);
	Voice *voice;

	while ((voice = end->channel_link.prev) != end) {
		unlink_channel_voice(voice);
		if (voice->flags & VOICE_PENDING) {
			cancel_sesq_voice(voice);
		} else {
			voice->flags &= ~VOICE_HOLD_MASK;
			key_off[voice->core] |= 1 << voice->number;
			prepend_channel_voice(voice, &channel->released);
			mark_release(voice);
		}
	}
}

void stop_note_id(Channel *channel, u_int id)
{
	Voice *end = CHANNEL_END(&channel->active);
	Voice *voice;

	for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
		if (voice->id == id) {
			Voice *next = voice->channel_link.next;

			unlink_channel_voice(voice);
			voice->flags &= ~VOICE_HOLD_MASK;
			if (voice->flags & VOICE_PENDING) {
				cancel_sesq_voice(voice);
			} else {
				release_lfo(&voice->pitch_lfo);
				release_lfo(&voice->volume_lfo);
				key_off[voice->core] |= 1 << voice->number;
				prepend_channel_voice(voice, &channel->released);
				mark_release(voice);
			}
			voice = next;
		}
	}
}

void stop_note_id_in_env(sceHSynEnv *env, u_int id)
{
	stop_note_id(&SYNTH_STATE(env)->channels[0], id);
}

void stop_matching_notes(Channel *channel, u_int index, u_int id, u_int mask)
{
	Voice *end = CHANNEL_END(&channel->active);
	Voice *voice;
	u_int match = id & mask;

	for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev) {
		if ((voice->id & mask) == match) {
			Voice *next = voice->channel_link.next;

			unlink_channel_voice(voice);
			voice->flags &= ~VOICE_HOLD_MASK;
			if (voice->flags & VOICE_PENDING) {
				cancel_sesq_voice(voice);
			} else {
				release_lfo(&voice->pitch_lfo);
				release_lfo(&voice->volume_lfo);
				key_off[voice->core] |= 1 << voice->number;
				prepend_channel_voice(voice, &channel->released);
				mark_release(voice);
			}
			voice = next;
		}
	}
}

void stop_matching_notes_in_env(sceHSynEnv *env, u_int index, u_int id, u_int mask)
{
	stop_matching_notes(&SYNTH_STATE(env)->channels[0], index, id, mask);
}

void silence_sesq(Channel *channel)
{
	Voice *heads[2];
	int i;

	heads[0] = CHANNEL_END(&channel->active);
	heads[1] = CHANNEL_END(&channel->released);
	for (i = 0; i < 2; i++) {
		Voice *end = heads[i];
		Voice *voice;

		while ((voice = end->channel_link.prev) != end) {
			key_off[voice->core] |= 1 << voice->number;
			hsynSdSetParam(SD_VP_ADSR2 | SD_VOICE(voice->core, voice->number), FAST_RELEASE);
			free_sesq_voice(voice);
		}
	}
}

void free_sesq_voice(Voice *voice)
{
	free_voice(voice);
}

int steal_sesq_voice(SynthState *state, u_short priority)
{
	Voice *candidate = NULL;
	Voice *end = CHANNEL_END(&state->channels[0].released);
	Voice *voice;

	for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
		if (voice->priority <= priority) {
			candidate = voice;
			priority = voice->priority;
		}
	}
	if (!candidate) {
		end = CHANNEL_END(&state->channels[0].active);

		for (voice = end->channel_link.next; voice != end; voice = voice->channel_link.next) {
			if (voice->priority <= priority) {
				candidate = voice;
				priority = voice->priority;
			}
		}
	}
	if (candidate) {
		key_off[candidate->core] |= 1 << candidate->number;
		hsynSdSetParam(SD_VP_ADSR2 | SD_VOICE(candidate->core, candidate->number), FAST_RELEASE);
		free_sesq_voice(candidate);
		return 1;
	}
	return 0;
}

int play_bank_note(sceHSynEnv *env, u_int index, int source, u_char number, u_char note, u_char velocity, char pan,
    u_short pitch, u_int id)
{
	SynthState *state = SYNTH_STATE(env);
	Channel *channel = &state->channels[0];
	SoundBank *bank;
	const sceHardSynthVagInfoChunk *vags;
	const sceHardSynthProgramParam *program = NULL;
	const sceHardSynthSampleSetChunk *sets;
	const sceHardSynthSampleChunk *samples;
	const sceHardSynthProgramChunk *table;
	const sceHardSynthSplitBlock *split;
	int remaining, i, played;
	const sceHardSynthSampleSetParam *set;
	const sceHardSynthSampleParam *sample;
	const sceHardSynthVagParam *vag;
	Voice *voice;
	u_short priority;

	bank = &state->banks[source];
	table = bank->programs;
	if (table && number <= table->maxProgramNumber && table->programOffsetAddr[number] != -1) {
		program = (const sceHardSynthProgramParam *)((const u_char *)table + table->programOffsetAddr[number]);
		if (!program->nSplit)
			program = NULL;
	}
	if (!program)
		return -1;
	channel->program = program;
	played = 0;
	remaining = program->nSplit;
	split = (const sceHardSynthSplitBlock *)((const u_char *)program + program->splitBlockAddr);
	sets = bank->sets;
	samples = bank->samples;
	vags = bank->vags;
	for (; remaining > 0; remaining--, split++) {
		if (note < (split->splitRangeLow & ~SCEHD_CROSSFADE)
		    || note > (split->splitRangeHigh & ~SCEHD_CROSSFADE))
			continue;
		if (split->sampleSetIndex > sets->maxSampleSetNumber)
			continue;
		set = (const sceHardSynthSampleSetParam *)((const u_char *)sets
		    + sets->sampleSetOffsetAddr[split->sampleSetIndex]);
		if (velocity < set->velLimitLow || velocity > set->velLimitHigh)
			continue;
		for (i = 0; i < set->nSample; i++) {
			if (set->sampleIndex[i] > samples->maxSampleNumber)
				continue;
			sample = (const sceHardSynthSampleParam *)((const u_char *)samples
			    + samples->sampleOffsetAddr[set->sampleIndex[i]]);
			if (velocity < (sample->velRangeLow & ~SCEHD_CROSSFADE)
			    || velocity > (sample->velRangeHigh & ~SCEHD_CROSSFADE))
				continue;
			vag = NULL;
			if (sample->VagIndex <= vags->maxVagInfoNumber) {
				vag = (const sceHardSynthVagParam *)((const u_char *)vags
				    + vags->vagInfoOffsetAddr[sample->VagIndex]);
				if (vag->vagOffsetAddr == -1)
					continue;
			}
			if (sample->sampleGroup)
				stop_group(channel, sample->sampleGroup);
			priority = sample->samplePriority + env->priority;
			if (state->voice_count >= env->maxPolyphony && !steal_sesq_voice(state, priority))
				return -1;
			if (synth_sesq_voice_limit && sesq_voices >= synth_sesq_voice_limit) {
				voice = choose_sesq_voice(priority, sample->sampleSpuAttr, 1, 1);
			} else {
				voice = take_free_voice(sample->sampleSpuAttr);
				if (!voice && scan_voices) {
					scan_voices = 0;
					if (reap_voices())
						voice = take_free_voice(sample->sampleSpuAttr);
				}
				if (!voice)
					voice = steal_sesq_active(priority, sample->sampleSpuAttr);
				if (!voice)
					voice = steal_sesq_pending(priority, sample->sampleSpuAttr);
			}
			if (!voice)
				continue;

			voice->flags = VOICE_PENDING | VOICE_KEY_ON;
			voice->state = state;
			voice->channel = channel;
			voice->instrument.program = program;
			voice->split = split;
			voice->sample = sample;
			voice->vag = vag;
			voice->body = bank->body;
			voice->level = 0;
			voice->glide = 0;
			voice->priority = priority;
			voice->bank_index = number;
			voice->note = note;
			voice->id = id;
			voice->velocity = velocity;
			voice->pitch_override = pitch;
			voice->group = sample->sampleGroup;
			voice->curve = set->velCurve;
			voice->detune = channel->next_bend;
			voice->expression_override = channel->next_expression;
			voice->pan_override = pan;
			voice->input_mode = sceHSynModeSESyn;
			voice->source = source;
			voice->wave_type = env->waveType;
			reset_pitch_ramp(voice);
			reset_volume_ramp(voice);
			reset_pan_ramp(voice);
			state->voice_count++;
			sesq_voices++;
			prepend_channel_voice(voice, &channel->active);
			played = 1;
			if (!(channel->portamento & MIDI_HIGH_BIT) && channel->portamento_time)
				start_glide(voice);
			prepare_voice(voice);
			prepend_voice(voice, &hsyn_pending_list[voice->core]);
			if (voice_status)
				voice_status->voice_state[voice->core][voice->number] =
				    VOICE_STAT_VALID | sceHSyn_VoiceStat_Pending | (char)index;
		}
	}
	if (played) {
		channel->next_bend = -1;
		channel->next_expression = MIDI_UNSET;
		channel->next_pan = -1;
	}
	return 0;
}

int play_effect_note(sceHSynEnv *env, u_int index, int source, u_char number, u_char note, u_char velocity, char pan,
    u_short pitch, u_int id)
{
	SynthState *state = SYNTH_STATE(env);
	Channel *channel = &state->channels[0];
	SoundBank *bank;
	const sceHardSynthSeTimbreChunk *effects;
	const sceHardSynthVagInfoChunk *vags;
	const sceHardSynthSeTimbreSetBlock *table;
	const sceHardSynthSeTimbreBlock *range;
	const sceHardSynthSeTimbreNoteBlock *timbre;
	const sceHardSynthVagParam *vag;
	Voice *voice;
	u_short priority;

	bank = &state->banks[0];
	if (!bank) /* redundant as written */
		return -1;
	effects = bank->setb;
	vags = bank->vags;
	if (!effects || !vags)
		return -1;
	if (source > effects->maxSeTimbreSetNumber)
		return -1;
	if (effects->seTimbreSetOffsetAddr[source] == -1)
		return -1;
	table =
	    (const sceHardSynthSeTimbreSetBlock *)((const u_char *)effects + effects->seTimbreSetOffsetAddr[source]);
	if (number > table->maxSeTimbreNumber)
		return -1;
	range = (const sceHardSynthSeTimbreBlock *)((const u_char *)effects + table->seTimbreOffsetAddr[number]);
	if (note < range->seTimbreNoteStart || note > range->seTimbreNoteEnd)
		return -1;
	timbre = (const sceHardSynthSeTimbreNoteBlock *)((const u_char *)range + range->seTimbreNoteBlockAddr
	    + range->seTimbreNoteBlockSize * (u_char)(note - range->seTimbreNoteStart));
	vag = NULL;
	if (timbre->VagIndex <= vags->maxVagInfoNumber) {
		vag = (const sceHardSynthVagParam *)((const u_char *)vags + vags->vagInfoOffsetAddr[timbre->VagIndex]);
		if (vag->vagOffsetAddr == -1)
			return -1;
	}
	if (timbre->seTimbreNoteGroup)
		limit_sesq_group(channel, timbre->seTimbreNoteGroup, timbre->seTimbreNoteGroupLimit);
	priority = timbre->seTimbreNotePriority + env->priority;
	if (state->voice_count >= env->maxPolyphony && !steal_sesq_voice(state, priority))
		return -1;
	voice = take_sesq_voice(timbre->seTimbreNoteSpuAttr);
	if (!voice && scan_voices) {
		scan_voices = 0;
		if (reap_voices())
			voice = take_sesq_voice(timbre->seTimbreNoteSpuAttr);
	}
	if (!voice)
		voice = steal_sesq_active(priority, timbre->seTimbreNoteSpuAttr);
	if (!voice)
		voice = steal_sesq_pending(priority, timbre->seTimbreNoteSpuAttr);
	if (!voice)
		return -1;

	voice->flags = VOICE_PENDING | VOICE_KEY_ON;
	voice->state = state;
	voice->channel = channel;
	voice->instrument.timbre = timbre;
	voice->split = NULL;
	voice->sample = NULL;
	voice->vag = vag;
	voice->body = bank->body;
	voice->level = 0;
	voice->glide = 0;
	voice->priority = priority;
	voice->bank_index = number;
	voice->note = note;
	voice->id = id;
	voice->velocity = velocity;
	voice->pitch_override = pitch;
	voice->group = timbre->seTimbreNoteGroup;
	voice->curve = timbre->seTimbreNoteVelCurve;
	voice->detune = -1;
	voice->expression_override = MIDI_UNSET;
	voice->pan_override = pan;
	voice->input_mode = sceHSynModeSESyn;
	voice->source = source;
	voice->wave_type = env->waveType;
	reset_pitch_ramp(voice);
	reset_volume_ramp(voice);
	reset_pan_ramp(voice);
	state->voice_count++;
	sesq_voices++;
	prepend_channel_voice(voice, &channel->active);
	prepare_sesq_voice(voice);
	prepend_voice(voice, &hsyn_pending_list[voice->core]);
	if (voice_status)
		voice_status->voice_state[voice->core][voice->number] =
		    VOICE_STAT_VALID | sceHSyn_VoiceStat_Pending | index;
	return 0;
}

int sesq_note_on(sceHSynEnv *env, u_int index, int source, u_char bank, u_char note, u_char velocity, char pan,
    u_short pitch, u_int id)
{
	switch (env->waveType) {
	case sceHSynTypeProgram:
		return play_bank_note(env, index, source, bank, note, velocity, pan, pitch, id);
	case sceHSynTypeTimbre:
		return play_effect_note(env, index, source, bank, note, velocity, pan, pitch, id);
	default:
		return -1;
	}
}

Voice *take_sesq_voice(u_char flags)
{
	return take_free_voice(flags);
}

Voice *choose_sesq_voice(u_short priority, u_char flags, int filter, int sesq_only)
{
	int core = HSYN_CORES - 1;
	Voice *candidate = NULL;
	u_short best_hold = VOICE_HOLD_MASK;
	u_int best_level = LEVEL_UNSET;
	u_short best_priority = priority;

	if (!(flags & VOICE_CORE_MASK))
		flags = VOICE_CORE_MASK;
	for (; core != -1; core--) {
		VoiceList *head;
		Voice *voice;

		if (!(flags & core_flags[core]))
			continue;
		head = &hsyn_active_list[core];
		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			u_short hold = voice->flags & VOICE_HOLD_MASK;

			if (filter) {
				if (sesq_only) {
					if (voice->input_mode != sceHSynModeSESyn)
						continue;
				} else if (voice->input_mode == sceHSynModeSESyn) {
					continue;
				}
			}
			if (hold < best_hold) {
				if (priority >= voice->priority) {
					best_priority = voice->priority;
					best_hold = hold;
					best_level = voice->level;
					candidate = voice;
				}
			} else if (hold == best_hold) {
				if (voice->priority == best_priority) {
					if (voice->level < best_level) {
						best_level = voice->level;
						candidate = voice;
					}
				} else if (voice->priority < best_priority) {
					best_priority = voice->priority;
					best_level = voice->level;
					candidate = voice;
				}
			}
		}
	}
	if (candidate) {
		key_off[candidate->core] |= 1 << candidate->number;
		recycle_voice(candidate);
	}
	return candidate;
}

Voice *steal_sesq_active(u_short priority, u_char flags)
{
	int filter = 1;
	int sesq_only = 0;

	if (!synth_sesq_voice_limit)
		filter = 0;
	else if (sesq_voices >= synth_sesq_voice_limit)
		sesq_only = 1;
	return choose_sesq_voice(priority, flags, filter, sesq_only);
}

Voice *steal_sesq_pending(u_short priority, u_char flags)
{
	int core = HSYN_CORES - 1;
	Voice *candidate = NULL;

	priority++;
	if (!(flags & VOICE_CORE_MASK))
		flags = VOICE_CORE_MASK;
	for (; core != -1; core--) {
		VoiceList *head;
		Voice *voice;

		if (!(flags & core_flags[core]))
			continue;
		head = &hsyn_pending_list[core];
		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			if (voice->priority < priority) {
				priority = voice->priority;
				candidate = voice;
			}
		}
	}
	if (candidate)
		recycle_voice(candidate);
	return candidate;
}

int limit_sesq_group(Channel *channel, u_char group, u_char limit)
{
	Voice *heads[2];
	int count = 0;
	int i;
	Voice *end, *voice;

	heads[0] = CHANNEL_END(&channel->released);
	heads[1] = CHANNEL_END(&channel->active);
	for (i = 0; i < 2; i++) {
		end = heads[i];

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev)
			if (voice->group == group)
				count++;
	}
	if (count <= limit)
		return 0;
	for (i = 0; i < 2; i++) {
		end = heads[i];

		for (voice = end->channel_link.prev; voice != end; voice = voice->channel_link.prev)
			if (voice->group == group)
				voice = stop_sesq_voice(voice, i == 1);
	}
	return 1;
}
