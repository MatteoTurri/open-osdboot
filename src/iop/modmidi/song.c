/* modmidi: Song commands, repeats and positioning within a song. */

#include <stdio.h>
#include "midi.h"

void update_song_volume(sceCslCtx *context, u_int index, Playback *playback)
{
	int volume;

	if (playback->song_state.fade_remaining) {
		volume = playback->song_state.volume - playback->song_state.target_volume;
		volume *= playback->song_state.fade_remaining;
		volume /= playback->song_state.fade_length;
		volume += playback->song_state.target_volume;
	} else {
		volume = playback->song_state.volume;
	}
	volume = volume * playback->song_state.scale / sceMidi_Volume0db;
	if (playback->song_state.last_volume != volume) {
		sceMidi_MidiSetVolume(context, index, sceMidi_MidiSetVolume_MasterVol, volume);
		playback->song_state.last_volume = volume;
	}
}

int get_environment(sceCslCtx *context, u_int index, sceMidiEnv **env, Playback **playback)
{
	if (context && (index = index * 2 + 1) < context->buffGrp->buffNum) {
		*env = context->buffGrp->buffCtx[index].buff;
		*playback = PLAYBACK(*env);
		return 1;
	}
	return 0;
}

void rewind_song(sceMidiEnv *env, SongPlayback *song)
{
	int i;

	env->status &= ~SONG_STATUS_MASK;
	song->cursor = song->start;
	for (i = SONG_REPEATS - 1; i >= 0; i--)
		song->repeats[i].cursor = NULL;
}

int sceMidi_SelectSong(sceCslCtx *context, u_int index, u_int song)
{
	sceMidiEnv *env;
	Playback *playback;
	const sceSeqSongChunk *table;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	table = playback->song;
	if (!table)
		return sceMidiError;
	if (song > table->maxSongNumber)
		return sceMidiError;
	if (table->songOffsetAddr[song] == -1)
		return sceMidiError;
	if (env->status & sceMidiSongStat_inPlay)
		sceMidi_SongPlaySwitch(context, index, sceMidi_SongPlayStop);
	playback->song_state.start = (const u_char *)playback->song + playback->song->songOffsetAddr[song];
	playback->song_state.fade_length = 0;
	playback->song_state.fade_remaining = 0;
	playback->song_state.volume = sceMidi_Volume0db;
	playback->song_state.scale = sceMidi_Volume0db;
	playback->song_state.last_volume = MIDI_UNSET;
	playback->song_state.seek_flags = 0;
	playback->song_state.pan = MIDI_PAN_CENTER;
	playback->song_state.tempo = MIDI_DEFAULT_TEMPO;
	playback->song_state.tempo_scale = sceMidi_RelativeTempoNoEffect;
	env->songNum = song;
	rewind_song(env, &playback->song_state);
	return sceMidiNoError;
}

void set_song_volume(Playback *playback, int volume)
{
	if (volume < 0)
		volume = 0;
	else if (volume > sceMidi_Volume0db)
		volume = sceMidi_Volume0db;
	playback->song_state.volume = volume;
}

void set_song_pan(Playback *playback, int pan)
{
	if (pan < 0)
		pan = 0;
	else if (pan > MIDI_DATA_MAX)
		pan = MIDI_DATA_MAX;
	playback->song_state.pan = pan;
}

void set_song_tempo(Playback *playback, int tempo)
{
	if (tempo < SONG_MIN_TEMPO)
		tempo = SONG_MIN_TEMPO;
	else if (tempo > sceMidi_MidiMaxTempo)
		tempo = sceMidi_MidiMaxTempo;
	playback->song_state.tempo = tempo;
}

int start_song(sceCslCtx *context, u_int index, sceMidiEnv *env, u_int track)
{
	Playback *playback = PLAYBACK(env);

	if (sceMidi_SelectMidi(context, index, track))
		return 0;
	sceMidi_MidiSetRelativeTempo(context, index, playback->song_state.tempo_scale);
	sceMidi_MidiSetAbsoluteTempo(context, index, playback->song_state.tempo);
	if (sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStart))
		return 0;
	update_song_volume(context, index, playback);
	broadcast(context, index, CONTROL_MESSAGE(CC_PAN, playback->song_state.pan), 3);
	env->status |= sceMidiSongStat_waitMidi;
	return 1;
}

static sceMidiLoopInfo control = { sceMidiLoopInfoType_Song };

int repeat_song(sceMidiEnv *env, u_char count)
{
	Playback *playback = PLAYBACK(env);
	SongRepeat *repeat;
	const u_char *cursor;
	u_int offset;
	int i;

	if (*playback->song_state.cursor != SONG_OFFSET) {
		if (midi_debug)
			printf("songRepeat Status Error %02x\n", *playback->song_state.cursor);
		return 0;
	}
	playback->song_state.cursor++;
	offset = *playback->song_state.cursor << 8;
	playback->song_state.cursor++;
	offset += *playback->song_state.cursor;
	playback->song_state.cursor++;
	control.loopTimes = count;
	control.loopId = (u_int)playback->song_state.cursor;
	if (count) {
		cursor = playback->song_state.cursor;
		for (repeat = playback->song_state.repeats, i = SONG_REPEATS; i; i--, repeat++) {
			if (repeat->cursor == cursor) {
				if (--repeat->remaining) {
					if (!env->repeatCallBack)
						break;
					control.loopCount = count - repeat->remaining + 1;
					if (env->repeatCallBack(&control, env->repeatCallBackPrivateData))
						break;
				}
				repeat->cursor = NULL;
				return 1;
			}
		}
		if (!i) {
			for (repeat = playback->song_state.repeats, i = SONG_REPEATS; i; i--, repeat++) {
				if (!repeat->cursor) {
					control.loopCount = 1;
					if (env->repeatCallBack
					    && !env->repeatCallBack(&control, env->repeatCallBackPrivateData))
						return 1;
					repeat->cursor = cursor;
					repeat->remaining = count;
					break;
				}
			}
			if (!i) {
				if (midi_debug)
					printf("songRepeat repeat table overflow\n");
				return 0;
			}
		}
	} else if (env->repeatCallBack) {
		control.loopCount = 0;
		if (!env->repeatCallBack(&control, env->repeatCallBackPrivateData))
			return 1;
	}
	playback->song_state.cursor = playback->song_state.start + offset;
	return 1;
}

void process_song(sceCslCtx *context, u_int index, sceMidiEnv *env)
{
	Playback *playback = PLAYBACK(env);
	u_char status, value;

	while (env->status & sceMidiSongStat_inPlay) {
		status = *playback->song_state.cursor;
		playback->song_state.cursor++;
		if (status == SONG_COMMAND)
			goto dispatch;
		if (midi_debug)
			printf("playSong unknown status %02x\n", status);
stop:
		sceMidi_SongPlaySwitch(context, index, sceMidi_SongPlayStop);
		return;

dispatch:
		status = *playback->song_state.cursor;
		playback->song_state.cursor++;
		value = *playback->song_state.cursor;
		playback->song_state.cursor++;
		switch (status) {
		case SONG_TRACK:
			if (start_song(context, index, env, value))
				return;
			playback->song_state.seek_flags &= ~SEEK_SEARCHING;
			break;
		case SONG_VOLUME_UP:
			set_song_volume(playback, value + playback->song_state.volume);
			break;
		case SONG_VOLUME_DOWN:
			set_song_volume(playback, playback->song_state.volume - value);
			break;
		case SONG_PAN:
			set_song_pan(playback, value);
			break;
		case SONG_PAN_RIGHT:
			set_song_pan(playback, value + playback->song_state.pan);
			break;
		case SONG_PAN_LEFT:
			set_song_pan(playback, playback->song_state.pan - value);
			break;
		case SONG_FADE_TIME:
			/* Each unit is a tenth of a second, in the same fixed point as the timer interval. */
			playback->song_state.fade_length = value * (100000U * MIDI_UNITY) / midi_interval;
			break;
		case SONG_FADE_TO:
			if (playback->song_state.volume != value)
				playback->song_state.fade_remaining = playback->song_state.fade_length;
			else
				playback->song_state.fade_remaining = 0;
			if (playback->song_state.fade_remaining) {
				playback->song_state.target_volume = value;
				break;
			}
			/* fall through */
		case SONG_VOLUME:
			set_song_volume(playback, value);
			break;
		case SONG_REPEAT:
			if (playback->song_state.seek_flags & SEEK_SEARCHING) {
				if ((status = *playback->song_state.cursor) != SONG_OFFSET) {
					if (midi_debug)
						printf("playSong loop ofst staus error %02x\n", status);
					goto stop;
				}
				playback->song_state.cursor += 3;
			} else if (!repeat_song(env, value)) {
				goto stop;
			}
			break;
		case SONG_TEMPO:
			set_song_tempo(playback, value);
			break;
		case SONG_FASTER:
			set_song_tempo(playback, value + playback->song_state.tempo);
			break;
		case SONG_SLOWER:
			set_song_tempo(playback, playback->song_state.tempo - value);
			break;
		case SONG_CONTROL:
			switch (value) {
			case SONG_SILENCE:
				sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStop);
				broadcast(context, index, CONTROL_MESSAGE(CC_ALL_SOUND_OFF, 0), 3);
				break;
			case SONG_STOP_TRACK:
				sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStop);
				break;
			case SONG_END:
				env->status = (env->status & ~(sceMidiSongStat_inPlay | sceMidiSongStat_waitMidi))
				    | sceMidiSongStat_dataEnd;
				break;
			default:
				if (midi_debug)
					printf("playSong unknown control %02x\n", value);
				goto stop;
			}
			break;
		default:
			if (midi_debug)
				printf("playSong unknown operation %02x\n", status);
			goto stop;
		}
	}
}

int sceMidi_SongPlaySwitch(sceCslCtx *context, u_int index, int mode)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	if (env->songNum == sceMidiEnv_NoSongNum)
		return sceMidiError;
	switch (mode) {
	case sceMidi_SongPlayStop:
		env->status &= ~SONG_STATUS_MASK;
		playback->song_state.seek_flags = 0;
		sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStop);
		if (playback->song_state.fade_remaining) {
			playback->song_state.fade_remaining = 0;
			playback->song_state.volume = playback->song_state.target_volume;
		}
		rewind_song(env, &playback->song_state);
		break;
	case sceMidi_SongPlayPause:
		env->status &= ~sceMidiSongStat_inPlay;
		playback->song_state.seek_flags = 0;
		sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStop);
		break;
	case sceMidi_SongPlayStart:
		if (env->status & sceMidiSongStat_inPlay)
			break;
		playback->song_state.seek_flags &= ~(SEEK_DELAYED | SEEK_WITH_PRE_COMMANDS);
		if (env->status & sceMidiSongStat_dataEnd) {
			env->status &= ~(sceMidiSongStat_inPlay | sceMidiSongStat_waitMidi);
		} else if (env->status & sceMidiSongStat_waitMidi) {
			env->status |= sceMidiSongStat_inPlay;
			sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStart);
		} else {
			env->status |= sceMidiSongStat_inPlay;
		}
		break;
	default:
		return sceMidiError;
	}
	return sceMidiNoError;
}

void play_song(sceCslCtx *context, int index, sceMidiEnv *env)
{
	Playback *playback;
	u_int flags;

	if (!(env->status & sceMidiSongStat_inPlay))
		return;
	playback = PLAYBACK(env);
	if (playback->song_state.fade_remaining) {
		if (!--playback->song_state.fade_remaining)
			playback->song_state.volume = playback->song_state.target_volume;
		update_song_volume(context, index, playback);
	}
	if ((env->status & (sceMidiSongStat_waitMidi | sceMidiStat_inPlay))
	    == (sceMidiSongStat_waitMidi | sceMidiStat_inPlay))
		return;
	if (playback->song_state.seek_flags & SEEK_DELAYED) {
		flags = env->status & SONG_STATUS_MASK;
		if (!search_song(env, playback, playback->song_state.seek_index,
		        playback->song_state.seek_flags & SEEK_WITH_PRE_COMMANDS))
			return;
		env->status |= flags;
	}
	process_song(context, index, env);
}

int sceMidi_SongSetVolume(sceCslCtx *context, u_int index, u_char scale)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	playback->song_state.scale = scale;
	if (env->status & sceMidiSongStat_waitMidi)
		update_song_volume(context, index, playback);
	return sceMidiNoError;
}

int sceMidi_SongVolumeChange(sceCslCtx *context, u_int index, u_char volume)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	set_song_volume(playback, volume);
	if (env->status & sceMidiSongStat_waitMidi)
		update_song_volume(context, index, playback);
	return sceMidiNoError;
}

int sceMidi_SongSetAbsoluteTempo(sceCslCtx *context, u_int index, u_char tempo)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	set_song_tempo(playback, tempo);
	if (env->status & sceMidiSongStat_waitMidi)
		sceMidi_MidiSetAbsoluteTempo(context, index, playback->song_state.tempo);
	return sceMidiNoError;
}

int sceMidi_SongSetRelativeTempo(sceCslCtx *context, u_int index, u_short scale)
{
	sceMidiEnv *env;
	Playback *playback;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	playback->song_state.tempo_scale = scale;
	if (env->status & sceMidiSongStat_waitMidi)
		sceMidi_MidiSetRelativeTempo(context, index, playback->song_state.tempo_scale);
	return sceMidiNoError;
}

int search_song(sceMidiEnv *env, Playback *playback, u_int position, int include_commands)
{
	const u_char *commands, *event;
	u_int tracks = 0;
	u_char status, value;

	rewind_song(env, &playback->song_state);
	commands = playback->song_state.cursor;
	playback->song_state.seek_flags = SEEK_SEARCHING;
	for (;;) {
		event = playback->song_state.cursor;
		status = *playback->song_state.cursor;
		playback->song_state.cursor++;
		if (status != SONG_COMMAND) {
			if (midi_debug)
				printf("searchPlay unknown status %02x\n", status);
			break;
		}
		status = *playback->song_state.cursor;
		playback->song_state.cursor++;
		value = *playback->song_state.cursor;
		playback->song_state.cursor++;
		switch (status) {
		case SONG_TRACK:
			if (++tracks > position) {
				if (!include_commands)
					playback->song_state.cursor = event;
				else
					playback->song_state.cursor = commands;
				playback->song_state.seek_flags = 0;
				return 1;
			}
			commands = playback->song_state.cursor;
			break;
		case SONG_CONTROL:
			if (value == SONG_END)
				goto ended;
			break;
		case SONG_REPEAT:
			if ((status = *playback->song_state.cursor) != SONG_OFFSET) {
				if (midi_debug)
					printf("searchPlay loop ofst staus error %02x\n", status);
				goto ended;
			}
			playback->song_state.cursor += 3;
			break;
		}
	}
ended:
	env->status = (env->status & ~(sceMidiSongStat_inPlay | sceMidiSongStat_waitMidi)) | sceMidiSongStat_dataEnd;
	playback->song_state.seek_flags = 0;
	return 0;
}

int sceMidi_SongSetLocation(sceCslCtx *context, u_int index, u_int position, u_int mode)
{
	sceMidiEnv *env;
	Playback *playback;
	u_int flags;

	if (!get_environment(context, index, &env, &playback))
		return sceMidiError;
	if (env->songNum == sceMidiEnv_NoSongNum)
		return sceMidiError;
	flags = env->status & SONG_STATUS_MASK;
	if (flags & sceMidiSongStat_inPlay) {
		if (mode & sceMidi_SSL_Delay) {
			playback->song_state.seek_flags =
			    mode & sceMidi_SSL_WithoutPreCommand ? SEEK_DELAYED : SEEK_DELAYED | SEEK_WITH_PRE_COMMANDS;
			playback->song_state.seek_index = position;
			return sceMidiNoError;
		}
		sceMidi_MidiPlaySwitch(context, index, sceMidi_MidiPlayStop);
		if (playback->song_state.fade_remaining) {
			playback->song_state.fade_remaining = 0;
			playback->song_state.volume = playback->song_state.target_volume;
		}
	}
	if (!search_song(env, playback, position, !(mode & sceMidi_SSL_WithoutPreCommand)))
		return sceMidiError;
	if (flags & sceMidiSongStat_inPlay)
		return sceMidi_SongPlaySwitch(context, index, sceMidi_SongPlayStart);
	return sceMidiNoError;
}
