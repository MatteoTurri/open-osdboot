/* modhsyn: Voice lists and per-tick updates of the SPU2 voice registers. */

#include <thbase.h>
#include "hsyn.h"
#include "sound.h"

#define KEY_ON_THRESHOLD 1000

VoiceList hsyn_free_list[HSYN_CORES], synth_reserved_list[HSYN_CORES];
VoiceList hsyn_active_list[HSYN_CORES], hsyn_pending_list[HSYN_CORES];
VoiceMix synth_dry_mix_bits[HSYN_CORES], wet_mix[HSYN_CORES];
u_int key_on_voices[HSYN_CORES], key_off[HSYN_CORES], noise_voice_bits[HSYN_CORES];
u_char hsyn_free_voice_counts[HSYN_CORES];
Voice voices[HSYN_CORES][VOICES_PER_CORE];

void init_voices(void)
{
	int core, i;

	synth_reserved_list[0].next = synth_reserved_list[0].prev = (Voice *)&synth_reserved_list[0];
	synth_reserved_list[1].next = synth_reserved_list[1].prev = (Voice *)&synth_reserved_list[1];
	hsyn_active_list[0].next = hsyn_active_list[0].prev = (Voice *)&hsyn_active_list[0];
	hsyn_active_list[1].next = hsyn_active_list[1].prev = (Voice *)&hsyn_active_list[1];
	hsyn_pending_list[0].next = hsyn_pending_list[0].prev = (Voice *)&hsyn_pending_list[0];
	hsyn_pending_list[1].next = hsyn_pending_list[1].prev = (Voice *)&hsyn_pending_list[1];
	hsyn_free_list[0].next = hsyn_free_list[0].prev = (Voice *)&hsyn_free_list[0];
	hsyn_free_list[1].next = hsyn_free_list[1].prev = (Voice *)&hsyn_free_list[1];
	for (core = 0; core < HSYN_CORES; core++) {
		for (i = 0; i < VOICES_PER_CORE; i++) {
			Voice *voice = &voices[core][i];

			voice->flags = 0;
			voice->state = NULL;
			voice->channel = NULL;
			voice->instrument.program = NULL;
			voice->split = NULL;
			voice->sample = NULL;
			voice->vag = NULL;
			voice->body = NULL;
			voice->level = 0;
			voice->detune = -1;
			voice->glide = 0;
			voice->priority = 0;
			voice->core = core;
			voice->number = i;
			voice->expression_override = MIDI_UNSET;
			voice->pan_override = -MIDI_UNITY;
			voice->id = MIDI_UNSET;
			voice->input_mode = sceHSynModeNone;
			voice->source = MIDI_UNSET;
			voice->pitch_override = 0;
			reset_pitch_ramp(voice);
			reset_volume_ramp(voice);
			reset_pan_ramp(voice);
			append_voice(voice, &hsyn_free_list[core]);
		}
	}
	hsyn_free_voice_counts[0] = hsyn_free_voice_counts[1] = VOICES_PER_CORE;
	key_off[0] = key_off[1] = 0;
	key_on_voices[0] = key_on_voices[1] = 0;
	noise_voice_bits[0] = noise_voice_bits[1] = 0;
	synth_dry_mix_bits[0].left = synth_dry_mix_bits[0].right = synth_dry_mix_bits[1].left =
	    synth_dry_mix_bits[1].right = 0;
	wet_mix[0].left = wet_mix[0].right = wet_mix[1].left = wet_mix[1].right = 0;
}

void prepend_voice(Voice *voice, VoiceList *head)
{
	Voice *adjacent;

	voice->core_link.prev = (Voice *)head;
	adjacent = head->next;
	voice->core_link.next = adjacent;
	head->next = voice;
	adjacent->core_link.prev = voice;
}

void append_voice(Voice *voice, VoiceList *head)
{
	Voice *adjacent;

	voice->core_link.next = (Voice *)head;
	adjacent = head->prev;
	voice->core_link.prev = adjacent;
	head->prev = voice;
	adjacent->core_link.next = voice;
}

void unlink_voice(Voice *voice)
{
	voice->core_link.next->core_link.prev = voice->core_link.prev;
	voice->core_link.prev->core_link.next = voice->core_link.next;
}

void prepend_channel_voice(Voice *voice, VoiceList *head)
{
	Voice *adjacent;

	voice->channel_link.prev = CHANNEL_END(head);
	adjacent = head->next;
	voice->channel_link.next = adjacent;
	head->next = voice;
	adjacent->channel_link.prev = voice;
}

void append_channel_voice(Voice *voice, VoiceList *head)
{
	Voice *adjacent;

	voice->channel_link.next = CHANNEL_END(head);
	adjacent = head->prev;
	voice->channel_link.prev = adjacent;
	head->prev = voice;
	adjacent->channel_link.next = voice;
}

void unlink_channel_voice(Voice *voice)
{
	voice->channel_link.next->channel_link.prev = voice->channel_link.prev;
	voice->channel_link.prev->channel_link.next = voice->channel_link.next;
}

int start_voices(void)
{
	int pending = 0;
	int core;

	for (core = 0; core < HSYN_CORES; core++) {
		if (key_off[core]) {
			hsynSdSetSwitch(SD_S_KOFF | core, key_off[core]);
			key_off[core] = 0;
		}
	}
	for (core = 0; core < HSYN_CORES; core++) {
		VoiceList *head = &hsyn_pending_list[core];
		Voice *voice;

		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			if (voice->input_mode == sceHSynModeSESyn && voice->note == MIDI_UNSET) {
				pending++;
				continue;
			}
			if (hsynSdGetParam(SD_VP_ENVX | SD_VOICE(core, voice->number)) < KEY_ON_THRESHOLD) {
				Voice *next = voice->core_link.next;

				switch (voice->wave_type) {
				case sceHSynTypeProgram:
					init_midi_voice(voice);
					break;
				case sceHSynTypeTimbre:
					init_sesq_voice(voice);
					break;
				}
				unlink_voice(voice);
				prepend_voice(voice, &hsyn_active_list[core]);
				voice = next;
			} else {
				pending++;
			}
		}
		if (key_on_voices[core]) {
			hsynSdSetSwitch(SD_S_KON | core, key_on_voices[core]);
			key_on_voices[core] = 0;
		}
	}
	return pending;
}

#define PAN_UNSET 0xffff
#define DETUNE_USE_CHANNEL 0x8000
#define PITCH_UNSET 0x7fffffff
#define PITCH_DEPTH_MAX 32767
#define PITCH_DEPTH_MIN (-32768)
#define VOLUME_DEPTH_MAX 127
#define VOLUME_DEPTH_MIN (-128)

short add_pitch_depth(short base, int key, int velocity)
{
	int depth = key + velocity + base;

	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	return depth;
}

char add_volume_depth(char base, int key, int velocity)
{
	int depth = key + velocity + base;

	if (depth > VOLUME_DEPTH_MAX)
		depth = VOLUME_DEPTH_MAX;
	else if (depth < VOLUME_DEPTH_MIN)
		depth = VOLUME_DEPTH_MIN;
	return depth;
}

u_short scale_envelope(u_short adsr, char amount, int distance, u_short mask, int shift)
{
	distance = distance * amount / SEMITONES_PER_OCTAVE;

	if (distance) {
		int value = (adsr >> shift) & mask;

		value += distance;

		if (value < 0)
			value = 0;
		else if (value > mask)
			value = mask;
		adsr = (adsr & ~(mask << shift)) | (value << shift);
	}
	return adsr;
}

u_short attack_decay(int note, const sceHardSynthSampleParam *sample)
{
	u_short adsr = sample->sampleAdsr1;

	if (sample->keyFollowAr)
		adsr = scale_envelope(adsr, sample->keyFollowAr, note - sample->keyFollowArCenter, 127, 8);
	if (sample->keyFollowDr)
		adsr = scale_envelope(adsr, sample->keyFollowDr, note - sample->keyFollowDrCenter, 15, 4);
	if (sample->keyFollowSl)
		adsr = scale_envelope(adsr, sample->keyFollowSl, note - sample->keyFollowSlCenter, 15, 0);
	return adsr;
}

u_short sustain_release(int note, const sceHardSynthSampleParam *sample)
{
	u_short adsr = sample->sampleAdsr2;

	if (sample->keyFollowSr)
		adsr = scale_envelope(adsr, sample->keyFollowSr, note - sample->keyFollowSrCenter, 127, 6);
	if (sample->keyFollowRr)
		adsr = scale_envelope(adsr, sample->keyFollowRr, note - sample->keyFollowRrCenter, 31, 0);
	return adsr;
}

void prepare_voice(Voice *voice)
{
	Channel *channel = voice->channel;
	const sceHardSynthProgramParam *program = voice->instrument.program;
	const sceHardSynthSampleParam *sample = voice->sample;
	const sceHardSynthSplitBlock *split = voice->split;
	sceHSynEnv *env = channel->env;
	int key, velocity, volume;
	short bend;
	char pan;

	init_lfo(&voice->pitch_lfo, program, env->lfoWaveTbl, env->lfoWaveNum, sample->sampleLfoAttr & PITCH_LFO_MASK,
	    sample->samplePitchLfoDelay, sample->samplePitchLfoFade, tick_period, 0);
	key = (voice->note - split->keyFollowPitchCenter) * split->keyFollowPitch / SEMITONES_PER_OCTAVE;
	velocity =
	    velocity_depth(voice, sample->velFollowPitch, sample->velFollowPitchCenter, sample->velFollowPitchVelCurve);
	voice->base_pitch_depth[0] = add_pitch_depth(program->progLfoPitchDepth, key, velocity);
	voice->base_pitch_depth[1] = add_pitch_depth(program->progLfoPitchDepth2, key, velocity);
	init_lfo(&voice->volume_lfo, program, env->lfoWaveTbl, env->lfoWaveNum, sample->sampleLfoAttr & VOLUME_LFO_MASK,
	    sample->sampleAmpLfoDelay, sample->sampleAmpLfoFade, tick_period, 1);
	key = (voice->note - split->keyFollowAmpCenter) * split->keyFollowAmp / SEMITONES_PER_OCTAVE;
	velocity =
	    velocity_depth(voice, sample->velFollowAmp, sample->velFollowAmpCenter, sample->velFollowAmpVelCurve);
	voice->base_volume_depth[0] = add_volume_depth(program->progLfoAmpDepth, key, velocity);
	voice->base_volume_depth[1] = add_volume_depth(program->progLfoAmpDepth2, key, velocity);
	set_voice_breath(voice, channel->breath);
	set_voice_modulation(voice, channel->modulation);
	velocity = apply_velocity_curve(voice->velocity, voice->curve, env->velocityMapTbl, env->velocityMapNum);
	volume = program->progVolume * split->splitVolume * sample->sampleVolume * velocity / (MIDI_UNITY * MIDI_UNITY);
	voice->base_volume = volume * velocity_volume(voice) >> 16;
	key = (voice->note - split->keyFollowPanCenter) * split->keyFollowPan;
	key += (voice->note - program->keyFollowPanCenter) * program->keyFollowPan;
	voice->pan_mode = program->progAttr & SCEHD_ROUND_PAN;
	calculate_pan(voice, key / SEMITONES_PER_OCTAVE);
	if (voice->pan_override & MIDI_HIGH_BIT) {
		pan = channel->pan;
	} else {
		pan = voice->pan_override - MIDI_PAN_CENTER;
		if (pan < -PAN_LIMIT)
			pan = -PAN_LIMIT;
	}
	set_voice_pan(voice, pan);
	voice->expression = voice->expression_override == MIDI_UNSET ? channel->expression : voice->expression_override;
	update_voice_volume(voice);
	voice->pan_left = voice->pan_right = PAN_UNSET;
	if (voice->vag) {
		voice->pitch = PITCH_UNSET;
		voice->rate = (voice->vag->vagSampleRate << 16) / (u_int)SD_SAMPLE_RATE;
		bend = voice->detune & DETUNE_USE_CHANNEL ? channel->pitch_bend : voice->detune - BEND_CENTER;
		bend_voice(voice, bend);
	}
}

#define NOISE_CLOCK_MAX 63
#define VOICE_ONESHOT 1
#define ENDX_DELAY 3

/* Preserve the mixer bits of the other voices on the same core. */
#define SET_MIX(output, routing, flag, bit) \
    {                          \
        if (routing & (flag))  \
            (output) |= bit;   \
        else                   \
            (output) &= ~bit;  \
    }

static inline void queue_key_on(Voice *voice, u_int bit)
{
	SysClock clock;

	hsynSdSetSwitch(SD_S_VMIXL | voice->core, synth_dry_mix_bits[voice->core].left);
	hsynSdSetSwitch(SD_S_VMIXR | voice->core, synth_dry_mix_bits[voice->core].right);
	hsynSdSetSwitch(SD_S_VMIXEL | voice->core, wet_mix[voice->core].left);
	hsynSdSetSwitch(SD_S_VMIXER | voice->core, wet_mix[voice->core].right);
	key_on_voices[voice->core] |= bit;
	key_core = voice->core;
	synth_last_voice = voice->number;
	GetSystemTime(&clock);
	SysClock2USec(&clock, &key_seconds, &synth_last_key_on_usec);
	voice->end_delay = ENDX_DELAY;
	voice->flags &= ~VOICE_PENDING;
	if (voice_status) {
		u_char *status = &voice_status->voice_state[voice->core][voice->number];

		*status = (*status & ~VOICE_STAT_STATE) | sceHSyn_VoiceStat_KeyOn;
	}
}

void init_midi_voice(Voice *voice)
{
	const sceHardSynthSampleParam *sample = voice->sample;
	u_int entry = SD_VOICE(voice->core, voice->number);
	u_int bit = 1 << voice->number;

	write_volume(voice);
	if (voice->vag) {
		noise_voice_bits[voice->core] &= ~bit;
		update_pitch(voice);
		hsynSdSetAddr(SD_VA_SSA | entry, (u_int)voice->body + voice->vag->vagOffsetAddr);
		hsynSdSetParam(SD_VP_ADSR1 | entry, attack_decay(voice->note, sample));
		hsynSdSetParam(SD_VP_ADSR2 | entry, sustain_release(voice->note, sample));
		if (!(voice->vag->vagAttribute & SCEHD_VAG_LOOP))
			voice->flags |= VOICE_ONESHOT;
	} else {
		u_int clock = voice->note;

		if (clock > NOISE_CLOCK_MAX)
			clock = NOISE_CLOCK_MAX;
		hsynSdSetCoreAttr(SD_C_NOISE_CLK | voice->core, clock);
		noise_voice_bits[voice->core] |= bit;
	}
	hsynSdSetSwitch(SD_S_NON | voice->core, noise_voice_bits[voice->core]);
	SET_MIX(synth_dry_mix_bits[voice->core].left, sample->sampleSpuAttr, SCEHD_SPU_DIRECTSEND_L, bit);
	SET_MIX(synth_dry_mix_bits[voice->core].right, sample->sampleSpuAttr, SCEHD_SPU_DIRECTSEND_R, bit);
	SET_MIX(wet_mix[voice->core].left, sample->sampleSpuAttr, SCEHD_SPU_EFFECTSEND_L, bit);
	SET_MIX(wet_mix[voice->core].right, sample->sampleSpuAttr, SCEHD_SPU_EFFECTSEND_R, bit);
	queue_key_on(voice, bit);
}

void update_pitch(Voice *voice)
{
	int pitch, note, fine, center;

	if (voice->pitch_lfo.sample >= 0)
		pitch = voice->pitch_depth[0];
	else
		pitch = voice->pitch_depth[1];
	pitch = pitch * voice->pitch_lfo.sample / LFO_AMPLITUDE;
	pitch += voice->bend + voice->glide;
	if (voice->input_mode == sceHSynModeSESyn && voice->pitch_ramp.state != RAMP_IDLE)
		pitch += voice->pitch_ramp.current;
	if (pitch == voice->pitch)
		return;
	voice->pitch = pitch;
	switch (voice->wave_type) {
	case sceHSynTypeTimbre:
		center = voice->note;
		note = voice->note + voice->instrument.timbre->seTimbreNoteTranspose;
		fine = voice->instrument.timbre->seTimbreNoteDetune;
		break;
	case sceHSynTypeProgram:
	default:
		center = voice->sample->sampleBaseNote;
		note = voice->note + voice->instrument.program->progTranspose + voice->split->splitTranspose;
		fine = voice->instrument.program->progDetune + voice->sample->sampleDetune + voice->split->splitDetune;
		break;
	}
	pitch += fine;
	if (pitch < 0) {
		note += pitch / MIDI_UNITY;
		pitch %= MIDI_UNITY;
		if (pitch) {
			pitch += MIDI_UNITY;
			note--;
		}
	}
	pitch = hsynSdNote2Pitch(center, 0, note, pitch);
	pitch = (u_int)(pitch * voice->rate) >> 16;
	if (pitch > SPU_MAX_PARAM)
		pitch = SPU_MAX_PARAM;
	if (voice->pitch_override)
		voice->pitch = pitch = voice->pitch_override;
	hsynSdSetParam(SD_VP_PITCH | SD_VOICE(voice->core, voice->number), pitch);
}

void bend_voice(Voice *voice, short bend)
{
	const sceHardSynthSplitBlock *split = voice->split;

	if (split) {
		int scale;

		if (bend >= 0)
			scale = split->splitBendRangeHigh;
		else
			scale = split->splitBendRangeLow;
		voice->bend = scale * bend / BEND_CENTER;
	}
}

void write_volume(Voice *voice)
{
	int volume = voice->volume;
	int modulation, gain;
	u_int left, right;
	u_int left_gain, right_gain;
	u_short entry;
	u_char in_phase;

	if (voice->input_mode == sceHSynModeSESyn && voice->volume_ramp.state != RAMP_IDLE)
		volume += voice->volume_ramp.current;
	volume = volume * voice->state->volume / sceHSyn_Volume_0db;
	if (voice->volume_lfo.sample >= 0)
		modulation = voice->volume_depth[0];
	else
		modulation = voice->volume_depth[1];
	gain = volume * (LFO_AMPLITUDE + voice->volume_lfo.sample * modulation / MIDI_UNITY) / LFO_AMPLITUDE;
	if (gain < 0)
		gain = 0;
	left_gain = voice->gain_left;
	if (voice->input_mode == sceHSynModeSESyn && voice->pan_ramp.state != RAMP_IDLE)
		left_gain = voice->pan_ramp.gain.left;
	left = left_gain * gain / MIDI_UNITY;
	if (left > SPU_MAX_PARAM)
		left = SPU_MAX_PARAM;
	right_gain = voice->gain_right;
	if (voice->input_mode == sceHSynModeSESyn && voice->pan_ramp.state != RAMP_IDLE)
		right_gain = voice->pan_ramp.gain.right;
	right = right_gain * gain / MIDI_UNITY;
	if (right > SPU_MAX_PARAM)
		right = SPU_MAX_PARAM;
	if (left == voice->pan_left && right == voice->pan_right)
		return;
	in_phase = voice->in_phase;
	entry = SD_VOICE(voice->core, voice->number);
	voice->pan_left = left;
	voice->pan_right = right;
	if (voice->input_mode == sceHSynModeSESyn && voice->pan_ramp.state != RAMP_IDLE)
		in_phase = voice->pan_ramp.in_phase;
	if (in_phase) {
		hsynSdSetParam(SD_VP_VOLL | entry, left);
		hsynSdSetParam(SD_VP_VOLR | entry, right);
	} else {
		hsynSdSetParam(SD_VP_VOLL | entry, -left & LEVEL_MAX);
		hsynSdSetParam(SD_VP_VOLR | entry, -right & LEVEL_MAX);
	}
}

void update_voice_volume(Voice *voice)
{
	voice->volume = (u_int)(voice->channel->volume * voice->expression * voice->base_volume) >> 14;
}

int velocity_depth(Voice *voice, char depth, u_char center, u_char curve)
{
	sceHSynEnv *env = voice->channel->env;

	return velocity_curve(voice->velocity, center, curve, env->velocityMapTbl, env->velocityMapNum) * depth / 65536;
}

void set_voice_breath(Voice *voice, u_char value)
{
	int depth;

	depth = value * voice->instrument.program->progLfoMidiAmpDepth / MIDI_UNITY + voice->base_volume_depth[0];
	if (depth > VOLUME_DEPTH_MAX)
		depth = VOLUME_DEPTH_MAX;
	else if (depth < VOLUME_DEPTH_MIN)
		depth = VOLUME_DEPTH_MIN;
	voice->volume_depth[0] = depth;

	depth = value * voice->instrument.program->progLfoMidiAmpDepth2 / MIDI_UNITY + voice->base_volume_depth[1];
	if (depth > VOLUME_DEPTH_MAX)
		depth = VOLUME_DEPTH_MAX;
	else if (depth < VOLUME_DEPTH_MIN)
		depth = VOLUME_DEPTH_MIN;
	voice->volume_depth[1] = depth;
}

void set_voice_modulation(Voice *voice, u_char value)
{
	int depth;

	depth = value * voice->instrument.program->progLfoMidiPitchDepth / MIDI_UNITY;
	depth += voice->base_pitch_depth[0];
	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	voice->pitch_depth[0] = depth;

	depth = value * voice->instrument.program->progLfoMidiPitchDepth2 / MIDI_UNITY;
	depth += voice->base_pitch_depth[1];
	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	voice->pitch_depth[1] = depth;
}

#define GAIN_UNITY 65536U

void calculate_pan(Voice *voice, int offset)
{
	int pan = voice->instrument.program->progPanpot;
	int split = voice->split->splitPanpot;
	int sample = voice->sample->samplePanpot;

	if (voice->pan_mode) {
		int center = pan - MIDI_UNITY;

		pan = center + (split + sample + offset);
		while (pan > MIDI_DATA_MAX)
			pan -= PAN_SPAN;
		while (pan < -MIDI_UNITY)
			pan += PAN_SPAN;
	} else {
		int center;

		if (pan < 0)
			pan = -pan;
		if (split < 0)
			split = -split;
		if (sample < 0)
			sample = -sample;
		center = pan - MIDI_UNITY;
		pan = center + (split + sample + offset);
		if (pan < 0)
			pan = 0;
		else if (pan > MIDI_DATA_MAX)
			pan = MIDI_DATA_MAX;
		voice->in_phase = 1;
	}
	voice->pan = pan;
}

void set_voice_pan(Voice *voice, char pan)
{
	int balance;

	voice->gain_left = voice->gain_right = MIDI_UNITY;
	voice->balance = 0;
	if (hsyn_force_mono)
		return;
	if (pan > PAN_LIMIT)
		pan = PAN_LIMIT;
	else if (pan < -PAN_LIMIT)
		pan = -PAN_LIMIT;
	if (voice->pan_mode) {
		int phase = 1;

		balance = voice->pan;
		if (balance < 0) {
			balance = -balance;
			phase = 0;
		}
		balance += pan;
		if (balance < 0) {
			phase ^= 1;
			balance = -balance;
		} else if (balance > MIDI_DATA_MAX) {
			phase ^= 1;
			balance = 2 * MIDI_UNITY - balance;
		}
		voice->in_phase = phase;
		balance -= MIDI_PAN_CENTER;
	} else {
		balance = pan + voice->pan - MIDI_PAN_CENTER;
	}
	if (balance > 0) {
		if (balance >= PAN_LIMIT)
			voice->gain_left = 0;
		else
			voice->gain_left = (PAN_LIMIT - balance) * MIDI_UNITY / PAN_LIMIT;
	} else if (balance < 0) {
		if (balance <= -PAN_LIMIT)
			voice->gain_right = 0;
		else
			voice->gain_right = (PAN_LIMIT + balance) * MIDI_UNITY / PAN_LIMIT;
	}
	voice->balance = balance;
}

u_int velocity_volume(Voice *voice)
{
	const sceHardSynthSampleParam *sample = voice->sample;
	const sceHardSynthSplitBlock *split = voice->split;
	u_int gain = GAIN_UNITY;
	int edge, center, distance;

	if (voice->velocity >= sample->velCrossFade) {
		if (sample->velRangeHigh & SCEHD_CROSSFADE) {
			edge = sample->velRangeHigh & ~SCEHD_CROSSFADE;
			center = sample->velCrossFade;
			if (edge != center) {
				edge++;
				distance = edge - voice->velocity;
				edge = edge - center;
				gain = gain * distance / edge;
			}
		}
	} else if (sample->velRangeLow & SCEHD_CROSSFADE) {
		edge = sample->velRangeLow & ~SCEHD_CROSSFADE;
		center = sample->velCrossFade;
		if (edge != center) {
			edge--;
			distance = voice->velocity - edge;
			edge = center - edge;
			gain = gain * distance / edge;
		}
	}

	if (voice->note >= split->splitCrossFade) {
		if (split->splitRangeHigh & SCEHD_CROSSFADE) {
			edge = split->splitRangeHigh & ~SCEHD_CROSSFADE;
			center = split->splitCrossFade;
			if (edge != center) {
				edge++;
				distance = edge - voice->note;
				edge = edge - center;
				gain = gain * distance / edge;
			}
		}
	} else if (split->splitRangeLow & SCEHD_CROSSFADE) {
		edge = split->splitRangeLow & ~SCEHD_CROSSFADE;
		center = split->splitCrossFade;
		if (edge != center) {
			edge--;
			distance = voice->note - edge;
			edge = center - edge;
			gain = gain * distance / edge;
		}
	}
	return gain;
}

int update_voices(void)
{
	int result = 0;
	int core;

	for (core = 0; core < HSYN_CORES; core++) {
		VoiceList *head = &hsyn_active_list[core];
		u_int ended = hsynSdGetSwitch(SD_S_ENDX | core);
		Voice *voice;

		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			u_short flags = voice->flags;

			if (scan_voices) {
				u_short level = hsynSdGetParam(SD_VP_ENVX | SD_VOICE(core, voice->number));

				if (flags & VOICE_HOLD_MASK) {
					if (voice->end_delay) {
						if (!(ended & (1 << voice->number)))
							voice->end_delay = 0;
						else
							voice->end_delay--;
						level = LEVEL_MAX;
					} else if ((ended & (1 << voice->number)) && !level) {
						goto finished;
					}
				} else if (!level) {
					goto finished;
				}
				goto active;
finished:
				{
					Voice *next = voice->core_link.next;

					free_voice(voice);
					if (voice_status) {
						u_char *status = &voice_status->voice_state[voice->core][voice->number];

						*status &= ~VOICE_STAT_STATE;
					}
					voice = next;
					continue;
				}
active:
				if (voice_status)
					voice_status->voice_env[voice->core][voice->number] = level;
			}
			if (voice->vag) {
				if (flags & (GLIDE_UP | GLIDE_DOWN)) {
					if (flags & GLIDE_UP) {
						voice->glide += voice->glide_step;
						if (voice->glide >= 0) {
							voice->glide = 0;
							voice->flags &= ~GLIDE_UP;
						}
					} else {
						voice->glide -= voice->glide_step;
						if (voice->glide <= 0) {
							voice->glide = 0;
							voice->flags &= ~GLIDE_DOWN;
						}
					}
				}
				advance_lfo(&voice->pitch_lfo);
				if (voice->input_mode == sceHSynModeSESyn)
					advance_pitch_ramp(&voice->pitch_ramp);
				update_pitch(voice);
			}
			advance_lfo(&voice->volume_lfo);
			if (voice->input_mode == sceHSynModeSESyn) {
				advance_pan_ramp(voice);
				advance_volume_ramp(voice);
			}
			write_volume(voice);
			result++;
		}
	}
	scan_voices = 1;
	return result;
}

int reap_voices(void)
{
	int result = 0;
	int core;

	for (core = 0; core < HSYN_CORES; core++) {
		VoiceList *head = &hsyn_active_list[core];
		u_int ended = hsynSdGetSwitch(SD_S_ENDX | core);
		Voice *voice;

		for (voice = head->prev; voice != (Voice *)head; voice = voice->core_link.prev) {
			u_short flags = voice->flags;
			u_short level = hsynSdGetParam(SD_VP_ENVX | SD_VOICE(core, voice->number));

			voice->level = level;
			if (flags & VOICE_HOLD_MASK) {
				if (voice->end_delay) {
					if (!(ended & (1 << voice->number)))
						voice->end_delay = 0;
					else
						voice->end_delay--;
					voice->level = LEVEL_MAX;
				} else if ((ended & (1 << voice->number)) && !level) {
					goto finished;
				}
			} else if (!level) {
				goto finished;
			}
			continue;

finished:
			{
				Voice *next = voice->core_link.next;

				free_voice(voice);
				if (voice_status) {
					u_char *status = &voice_status->voice_state[voice->core][voice->number];

					*status &= ~VOICE_STAT_STATE;
				}
				voice = next;
				result = 1;
			}
		}
	}
	return result;
}

void start_glide(Voice *voice)
{
	int distance = (voice->channel->portamento - voice->note) * MIDI_UNITY;

	voice->glide = distance;
	if (distance < 0) {
		distance = -distance;
		voice->flags |= GLIDE_UP;
	} else {
		voice->flags |= GLIDE_DOWN;
	}
	distance = distance * tick_period / voice->channel->portamento_time;
	voice->glide_step = distance / (1 << TIME_FRAC_BITS);
}

void prepare_sesq_voice(Voice *voice)
{
	const sceHardSynthSeTimbreNoteBlock *timbre = voice->instrument.timbre;
	Channel *channel = voice->channel;
	sceHSynEnv *env = channel->env;
	int velocity;
	char pan;

	init_sesq_lfo(&voice->pitch_lfo, timbre, env->lfoWaveTbl, env->lfoWaveNum,
	    timbre->seTimbreNoteLfoAttr & PITCH_LFO_MASK, timbre->seTimbreNotePitchLfoDelay,
	    timbre->seTimbreNotePitchLfoFade, tick_period, 0);
	velocity = velocity_depth(voice, timbre->seTimbreNoteVelFollowPitch, timbre->seTimbreNoteVelFollowPitchCenter,
	    timbre->seTimbreNoteVelFollowPitchCurve);
	voice->base_pitch_depth[0] = add_pitch_depth(timbre->seTimbreNotePitchLfoDepth, 0, velocity);
	voice->base_pitch_depth[1] = add_pitch_depth(timbre->seTimbreNotePitchLfoDepth2, 0, velocity);
	init_sesq_lfo(&voice->volume_lfo, timbre, env->lfoWaveTbl, env->lfoWaveNum,
	    timbre->seTimbreNoteLfoAttr & VOLUME_LFO_MASK, timbre->seTimbreNoteAmpLfoDelay,
	    timbre->seTimbreNoteAmpLfoFade, tick_period, 1);
	velocity = velocity_depth(voice, timbre->seTimbreNoteVelFollowAmp, timbre->seTimbreNoteVelFollowAmpCenter,
	    timbre->seTimbreNoteVelFollowAmpCurve);
	voice->base_volume_depth[0] = add_volume_depth(timbre->seTimbreNoteAmpLfoDepth, 0, velocity);
	voice->base_volume_depth[1] = add_volume_depth(timbre->seTimbreNoteAmpLfoDepth2, 0, velocity);
	set_sesq_breath(voice, channel->breath);
	set_sesq_modulation(voice, channel->modulation);
	velocity = apply_velocity_curve(voice->velocity, voice->curve, env->velocityMapTbl, env->velocityMapNum);
	voice->base_volume = timbre->seTimbreNoteVolume * velocity;
	voice->pan_mode = timbre->seTimbreNoteAttr & SCEHD_ROUND_PAN;
	calculate_sesq_pan(voice);
	if ((u_char)voice->pan_override == MIDI_UNITY) {
		pan = 0;
	} else {
		pan = voice->pan_override - MIDI_PAN_CENTER;
		if (pan < -PAN_LIMIT)
			pan = -PAN_LIMIT;
	}
	set_voice_pan(voice, pan);
	voice->expression = channel->expression;
	update_voice_volume(voice);
	voice->pan_left = voice->pan_right = PAN_UNSET;
	if (voice->vag) {
		voice->pitch = PITCH_UNSET;
		voice->rate = (voice->vag->vagSampleRate << 16) / (u_int)SD_SAMPLE_RATE;
		voice->bend = 0;
	}
}

void init_sesq_voice(Voice *voice)
{
	const sceHardSynthSeTimbreNoteBlock *timbre = voice->instrument.timbre;
	u_int entry = SD_VOICE(voice->core, voice->number);
	u_int bit = 1 << voice->number;

	write_volume(voice);
	if (voice->vag) {
		noise_voice_bits[voice->core] &= ~bit;
		update_pitch(voice);
		hsynSdSetAddr(SD_VA_SSA | entry, (u_int)voice->body + voice->vag->vagOffsetAddr);
		hsynSdSetParam(SD_VP_ADSR1 | entry, timbre->seTimbreNoteAdsr1);
		hsynSdSetParam(SD_VP_ADSR2 | entry, timbre->seTimbreNoteAdsr2);
		if (!(voice->vag->vagAttribute & SCEHD_VAG_LOOP))
			voice->flags |= VOICE_ONESHOT;
	} else {
		u_int clock = voice->note;

		if (clock > NOISE_CLOCK_MAX)
			clock = NOISE_CLOCK_MAX;
		hsynSdSetCoreAttr(SD_C_NOISE_CLK | voice->core, clock);
		noise_voice_bits[voice->core] |= bit;
	}
	hsynSdSetSwitch(SD_S_NON | voice->core, noise_voice_bits[voice->core]);
	SET_MIX(synth_dry_mix_bits[voice->core].left, timbre->seTimbreNoteSpuAttr, SCEHD_SPU_DIRECTSEND_L, bit);
	SET_MIX(synth_dry_mix_bits[voice->core].right, timbre->seTimbreNoteSpuAttr, SCEHD_SPU_DIRECTSEND_R, bit);
	SET_MIX(wet_mix[voice->core].left, timbre->seTimbreNoteSpuAttr, SCEHD_SPU_EFFECTSEND_L, bit);
	SET_MIX(wet_mix[voice->core].right, timbre->seTimbreNoteSpuAttr, SCEHD_SPU_EFFECTSEND_R, bit);
	queue_key_on(voice, bit);
}

void set_sesq_breath(Voice *voice, u_char value)
{
	const sceHardSynthSeTimbreNoteBlock *timbre = voice->instrument.timbre;
	int depth;

	depth = value * timbre->seTimbreNoteAmpLfoDepth / MIDI_UNITY + voice->base_volume_depth[0];
	if (depth > VOLUME_DEPTH_MAX)
		depth = VOLUME_DEPTH_MAX;
	else if (depth < VOLUME_DEPTH_MIN)
		depth = VOLUME_DEPTH_MIN;
	voice->volume_depth[0] = depth;

	depth = value * timbre->seTimbreNoteAmpLfoDepth2 / MIDI_UNITY + voice->base_volume_depth[1];
	if (depth > VOLUME_DEPTH_MAX)
		depth = VOLUME_DEPTH_MAX;
	else if (depth < VOLUME_DEPTH_MIN)
		depth = VOLUME_DEPTH_MIN;
	voice->volume_depth[1] = depth;
}

void set_sesq_modulation(Voice *voice, u_char value)
{
	const sceHardSynthSeTimbreNoteBlock *timbre = voice->instrument.timbre;
	int depth;

	depth = value * timbre->seTimbreNotePitchLfoDepth / MIDI_UNITY;
	depth += voice->base_pitch_depth[0];
	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	voice->pitch_depth[0] = depth;

	depth = value * timbre->seTimbreNotePitchLfoDepth2 / MIDI_UNITY;
	depth += voice->base_pitch_depth[1];
	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	voice->pitch_depth[1] = depth;
}

void set_sesq_pitch_depth(Voice *voice, u_short value)
{
	const sceHardSynthSeTimbreNoteBlock *timbre = voice->instrument.timbre;
	int depth;

	depth = value * timbre->seTimbreNotePitchLfoDepth / MIDI_UNITY;
	depth += voice->base_pitch_depth[0];
	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	voice->pitch_depth[0] = depth;

	depth = value * timbre->seTimbreNotePitchLfoDepth2 / MIDI_UNITY;
	depth += voice->base_pitch_depth[1];
	if (depth > PITCH_DEPTH_MAX)
		depth = PITCH_DEPTH_MAX;
	else if (depth < PITCH_DEPTH_MIN)
		depth = PITCH_DEPTH_MIN;
	voice->pitch_depth[1] = depth;
}

void calculate_sesq_pan(Voice *voice)
{
	int pan = voice->instrument.timbre->seTimbreNotePanpot;

	if (voice->pan_mode) {
		while (pan > MIDI_DATA_MAX)
			pan -= PAN_SPAN;
		while (pan < -MIDI_UNITY)
			pan += PAN_SPAN;
	} else {
		if (pan < 0)
			pan = -pan;
		if (pan < 0) /* redundant as written */
			pan = 0;
		else if (pan > MIDI_DATA_MAX)
			pan = MIDI_DATA_MAX;
		voice->in_phase = 1;
	}
	voice->pan = pan;
}
