/* modmidi: SCEI sequence files contain an optional song table and a MIDI track table. */

#include <stdio.h>
#include "midi.h"

static char __ps2_libinfo__[16] = "PsIImodmidi 2300"; /* unused, but part of the layout */
u_int midi_interval;

int sceMidi_Init(sceCslCtx *context, u_int interval)
{
	sceCslBuffGrp *list;
	sceCslBuffCtx *buffers;
	int i, j, count;

	if (sizeof(Playback) != sceMidiEnvSize)
		printf("sceMidiEnvSize Error %d, real = %d\n", sceMidiEnvSize, (int)sizeof(Playback));
	midi_interval = interval * MIDI_UNITY;
	if (!context)
		return sceMidiError;
	list = context->buffGrp;
	if (context->buffGrpNum < 2 || !list)
		return sceMidiError;
	count = list->buffNum;
	buffers = list->buffCtx;
	if (count < 2 || !buffers)
		return sceMidiError;
	for (i = 0; i * 2 + 1 < list->buffNum; i++) {
		sceMidiEnv *env = buffers[i * 2 + 1].buff;

		if (!env)
			return sceMidiError;
		for (j = 0; j < MIDI_CHANNELS; j++)
			env->outPort[j] = 1;
		env->excOutPort = 1;
		env->chMsgCallBack = NULL;
		env->metaMsgCallBack = NULL;
		env->excMsgCallBack = NULL;
		env->repeatCallBack = NULL;
		sceMidi_Load(context, i);
	}
	list++;
	buffers = list->buffCtx;
	if (!list->buffNum || !buffers)
		return sceMidiError;
	i = 0;
	while (i++ < list->buffNum) {
		sceCslMidiStream *output = buffers->buff;

		if (!output)
			return sceMidiError;
		buffers++;
		output->validsize = 0;
	}
	return sceMidiNoError;
}

/* The four-character IDs are stored most significant character first in each word. */
int match_chunk(u_int vendor, u_int type, const char *vendor_name, const char *type_name)
{
	char *v = (char *)&vendor;
	char *t = (char *)&type;
	u_int i;

	if (midi_verbose)
		printf("[%c%c%c%c] [%c%c%c%c]\n", v[3], v[2], v[1], v[0], t[3], t[2], t[1], t[0]);
	for (i = 0; i < sizeof(vendor); i++) {
		if (v[i] != vendor_name[3 - i] || t[i] != type_name[3 - i])
			return 0;
	}
	return 1;
}

int sceMidi_Load(sceCslCtx *context, u_int index)
{
	sceMidiEnv *env;
	Playback *playback;
	const sceSeqVersionChunk *version;
	const sceSeqSongChunk *song;
	const sceSeqMidiChunk *midi;
	const sceSeqHeaderChunk *sequence;
	int i;

	if (!context || index * 2 + 1 >= context->buffGrp->buffNum)
		return sceMidiError;
	env = context->buffGrp->buffCtx[index * 2 + 1].buff;
	playback = PLAYBACK(env);
	env->songNum = sceMidiEnv_NoSongNum;
	env->midiNum = sceMidiEnv_NoMidiNum;
	env->position = 0;
	env->status = 0;
	playback->sequence = NULL;
	playback->midi = NULL;
	playback->song = NULL;
	playback->channel_mask = 0;
	for (i = 0; i < MIDI_CHANNELS; i++)
		playback->channel_scale[i] = sceMidi_Volume0db;
	playback->volume = sceMidi_Volume0db;

	version = context->buffGrp->buffCtx[index * 2].buff;
	if (!version)
		return sceMidiError;
	if (!SCEI_CHUNK_IS(version, "Vers"))
		return sceMidiError;
	sequence = (const sceSeqHeaderChunk *)((const char *)version + version->chunkSize);
	if (!SCEI_CHUNK_IS(sequence, "Sequ"))
		return sceMidiError;
	if (sequence->songChunkAddr != -1) {
		song = (const sceSeqSongChunk *)((const char *)version + sequence->songChunkAddr);
		if (!SCEI_CHUNK_IS(song, "Song"))
			song = NULL;
	} else {
		song = NULL;
	}
	if (sequence->midiChunkAddr == -1)
		return sceMidiError;
	midi = (const sceSeqMidiChunk *)((const char *)version + sequence->midiChunkAddr);
	if (SCEI_CHUNK_IS(midi, "Midi")) {
		playback->sequence = sequence;
		playback->midi = midi;
		playback->song = song;
		env->status = sceMidiStat_ready;
		return sceMidiNoError;
	}
	return sceMidiError;
}

int sceMidi_ATick(sceCslCtx *context)
{
	sceCslBuffGrp *inputs = context->buffGrp;
	sceCslBuffGrp *outputs = inputs + 1;
	int i;

	for (i = 1; i < inputs->buffNum; i += 2) {
		sceMidiEnv *env = inputs->buffCtx[i].buff;

		if (env->status & sceMidiStat_inPlay)
			play_track(env, outputs);
		if (env->status & sceMidiSongStat_inPlay)
			play_song(context, i / 2, env);
	}
	return sceMidiNoError;
}
