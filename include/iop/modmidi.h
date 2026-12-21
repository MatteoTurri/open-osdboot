/* modmidi: the MIDI sequencer of the Component Sound Library. It plays the
   sequences of an .sq file into MIDI streams (library modmidi). */

#ifndef IOP_MODMIDI_H
#define IOP_MODMIDI_H

#include <types.h>
#include <csl.h>

#define sceMidiNoError          0
#define sceMidiError            (-1)

#define sceMidiNumMidiCh        16
#define sceMidiEnvSize          468

#define sceMidiEnv_NoSongNum    (-1)
#define sceMidiEnv_NoMidiNum    (-1)

/* What the repeat callback is told before a loop jumps back. */
typedef struct {
#define sceMidiLoopInfoType_Midi    0
#define sceMidiLoopInfoType_Song    1
	u_char type;
	u_char loopTimes;
	u_char loopCount;
	u_int loopId;
} sceMidiLoopInfo;

#define sceMidiStat_ready           (1 << 0)
#define sceMidiStat_inPlay          (1 << 1)
#define sceMidiStat_dataEnd         (1 << 2)
#define sceMidiStat_noLoop          (1 << 3)
#define sceMidiSongStat_inPlay      (1 << 8)
#define sceMidiSongStat_waitMidi    (1 << 9)
#define sceMidiSongStat_dataEnd     (1 << 10)

/* A port: buffCtx[2 * port] holds the .sq file, buffCtx[2 * port + 1] this. */
typedef struct {
	u_int songNum;
	u_int midiNum;
	u_int position;
	u_int status;
	u_short outPort[sceMidiNumMidiCh];
	u_short excOutPort;
#define sceMidi_ChMsgNoData 0
	u_int (*chMsgCallBack)(u_int, u_int);
	u_int chMsgCallBackPrivateData;
	int (*metaMsgCallBack)(u_char, u_char *, u_int, u_int);
	u_int metaMsgCallBackPrivateData;
	int (*excMsgCallBack)(u_char *, u_int, u_int);
	u_int excMsgCallBackPrivateData;
	int (*repeatCallBack)(sceMidiLoopInfo *, u_int);
	u_int repeatCallBackPrivateData;
	u_char system[sceMidiEnvSize];
} sceMidiEnv;

#define sceMidi_RelativeTempoNoEffect   0x100

#define sceMidi_SongPlayStop        0
#define sceMidi_SongPlayPause       1
#define sceMidi_SongPlayStart       2

#define sceMidi_MidiPlayStop        0
#define sceMidi_MidiPlayStart       1

#define sceMidi_GetEnv(x, y)    ((sceMidiEnv *)(x)->buffGrp[0].buffCtx[((y) * 2) + 1].buff)
#define sceMidi_isInPlay(x, y)  ((sceMidi_GetEnv(x, y)->status) & sceMidiStat_inPlay)
#define sceMidi_isDataEnd(x, y) ((sceMidi_GetEnv(x, y)->status) & sceMidiStat_dataEnd)

#define sceMidi_Volume0db       128
#define sceMidi_MidiMinTempo    20
#define sceMidi_MidiMaxTempo    255

int sceMidi_Init(sceCslCtx *context, u_int interval);
int sceMidi_ATick(sceCslCtx *context);
int sceMidi_Load(sceCslCtx *context, u_int index);

/* the song chunk */
int sceMidi_SelectSong(sceCslCtx *context, u_int index, u_int song);
int sceMidi_SongPlaySwitch(sceCslCtx *context, u_int index, int mode);
int sceMidi_SongSetVolume(sceCslCtx *context, u_int index, u_char scale);
int sceMidi_SongVolumeChange(sceCslCtx *context, u_int index, u_char volume);
int sceMidi_SongSetAbsoluteTempo(sceCslCtx *context, u_int index, u_char tempo);
int sceMidi_SongSetRelativeTempo(sceCslCtx *context, u_int index, u_short scale);
#define sceMidi_SSL_Now                 (0 << 0)
#define sceMidi_SSL_Delay               (1 << 0)
#define sceMidi_SSL_WithPreCommand      (0 << 1)
#define sceMidi_SSL_WithoutPreCommand   (1 << 1)
int sceMidi_SongSetLocation(sceCslCtx *context, u_int index, u_int position, u_int mode);

/* the midi chunk */
int sceMidi_SelectMidi(sceCslCtx *context, u_int index, u_int track);
int sceMidi_MidiPlaySwitch(sceCslCtx *context, u_int index, int mode);
int sceMidi_MidiSetLocation(sceCslCtx *context, u_int index, u_int position);
#define sceMidi_MidiSetVolume_MasterVol 0xff
int sceMidi_MidiSetVolume(sceCslCtx *context, u_int index, u_char channel, u_char scale);
#define sceMidi_MidiVolumeChange_AllMIDIChannel 0xff
int sceMidi_MidiVolumeChange(sceCslCtx *context, u_int index, u_char channel, u_char volume);
int sceMidi_MidiSetAbsoluteTempo(sceCslCtx *context, u_int index, u_char bpm);
u_char sceMidi_MidiGetAbsoluteTempo(sceCslCtx *context, u_int index);
int sceMidi_MidiSetRelativeTempo(sceCslCtx *context, u_int index, u_short scale);
u_short sceMidi_MidiGetRelativeTempo(sceCslCtx *context, u_int index);

#endif
