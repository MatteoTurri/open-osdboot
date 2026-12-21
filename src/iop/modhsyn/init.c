/* modhsyn: Synthesizer ports, initial voice state and waveform transfers. */

#include "hsyn.h"
#include "sound.h"

#define USEC_PER_MSEC 1000

static char __ps2_libinfo__[16] = "PsIImodhsyn 2330"; /* unused, but part of the layout */

sceHSyn_VoiceStat *voice_status;
u_int tick_period;
u_char synth_sesq_voice_limit;
u_char hsyn_force_mono;
u_char key_core; /* unused, but part of the layout */
u_char synth_last_voice;
u_int hsyn_masked_bits[HSYN_CORES];
int scan_voices;
u_char sesq_voices;
u_char midi_voices;

int sceHSyn_Init(sceCslCtx *context, u_int interval)
{
	sceCslBuffGrp *list;
	sceCslBuffCtx *buffers;
	int count, i, j;

	voice_status = NULL;
	tick_period = (interval << TIME_FRAC_BITS) / USEC_PER_MSEC;
	if (!context)
		return sceHSynError;
	list = context->buffGrp;
	if (!context->buffGrpNum || !list)
		return sceHSynError;
	count = list->buffNum;
	buffers = list->buffCtx;
	if (count < 2 || !buffers)
		return sceHSynError;
	for (i = 0; i * 2 + 1 < list->buffNum; i++) {
		sceHSynEnv *env;
		SynthState *state;
		int slot;

		if (!buffers[i * 2].buff)
			return sceHSynError;
		env = buffers[i * 2 + 1].buff;
		if (!env)
			return sceHSynError;
		env->priority = 0;
		env->maxPolyphony = HSYN_VOICES;
		env->portMode = sceHSynModeHSyn;
		env->waveType = sceHSynTypeProgram;
		env->lfoWaveNum = 0;
		env->lfoWaveTbl = NULL;
		env->velocityMapNum = 0;
		env->velocityMapTbl = NULL;
		state = SYNTH_STATE(env);
		state->volume = sceHSyn_Volume_0db;
		state->voice_count = 0;
		for (slot = 0; slot < HSYN_BANKS; slot++) {
			SoundBank *bank = &state->banks[slot];

			bank->header = NULL;
			bank->programs = NULL;
			bank->sets = NULL;
			bank->samples = NULL;
			bank->vags = NULL;
			bank->setb = NULL;
			bank->body = NULL;
		}
		for (j = 0; j < MIDI_CHANNELS; j++)
			init_channel(&state->channels[j], env);
	}
	if (!i)
		return sceHSynError;
	init_voices();
	synth_last_voice = MIDI_UNSET;
	hsyn_masked_bits[0] = hsyn_masked_bits[1] = 0;
	hsyn_force_mono = 0;
	scan_voices = 1;
	synth_sesq_voice_limit = 0;
	sesq_voices = 0;
	midi_voices = 0;
	return sceHSynNoError;
}

int sceHSyn_VoiceTrans(short channel, u_char *src, u_char *dest, u_int size)
{
	u_int aligned = size / SD_DMA_BLOCK_BYTES * SD_DMA_BLOCK_BYTES;
	int transferred;

	if (size % SD_DMA_BLOCK_BYTES)
		aligned += SD_DMA_BLOCK_BYTES;
	hsynSdVoiceTransStatus(channel, SD_TRANS_STATUS_WAIT);
	transferred = hsynSdVoiceTrans(channel, SD_TRANS_MODE_WRITE, src, dest, size);
	hsynSdVoiceTransStatus(channel, SD_TRANS_STATUS_WAIT);
	return transferred == aligned ? sceHSynNoError : sceHSynError;
}
