/* modhsyn: the synthesizer of the Component Sound Library. It plays the MIDI
   streams of its ports on the voices of the SPU2, with the instruments of
   .hd banks (library modhsyn). */

#ifndef IOP_MODHSYN_H
#define IOP_MODHSYN_H

#include <types.h>
#include <csl.h>

#define sceHSynNoError  0
#define sceHSynError    (-1)

typedef struct {
	u_char id;
	u_short waveLen;            /* in samples */
	short *wave;
} sceHSynUserLfoWave;

#define sceHSynMinVelocity  1
#define sceHSynNumVelocity  126
typedef struct {
	u_char velMap[sceHSynNumVelocity];
} sceHSynUserVelocityMap;

#define sceHSynEnvSize  1348

/* A port: buffCtx[2 * port] is its input stream, buffCtx[2 * port + 1] this. */
typedef struct {
	u_char priority;
	u_char maxPolyphony;
#define sceHSynModeHSyn     0
#define sceHSynModeSESyn    1
#define sceHSynModeNone     0xff
	u_char portMode;            /* what the input stream carries */
#define sceHSynTypeHSyn     0
#define sceHSynTypeSESyn    1
#define sceHSynTypeProgram  0
#define sceHSynTypeTimbre   1
	u_char waveType;            /* how the notes of the SE mode find their sound */
	int lfoWaveNum;
	sceHSynUserLfoWave *lfoWaveTbl;
	int velocityMapNum;
	sceHSynUserVelocityMap *velocityMapTbl;
	u_char system[sceHSynEnvSize];
} sceHSynEnv;

#define sceHSyn_GetEnv(x, y) ((sceHSynEnv *)(x)->buffGrp[0].buffCtx[((y) * 2) + 1].buff)

int sceHSyn_Init(sceCslCtx *context, u_int interval);
int sceHSyn_ATick(sceCslCtx *context);
#define sceHSynMaxBank  15
int sceHSyn_Load(sceCslCtx *context, u_int index, void *body, void *header, u_int slot);
int sceHSyn_VoiceTrans(short channel, u_char *src, u_char *dest, u_int size);
#define sceHSyn_VoisTrans(w, x, y, z) sceHSyn_VoiceTrans(w, x, y, z)
int sceHSyn_SetReservVoice(u_int *masks);
#define sceHSyn_Volume_0db  0x100
int sceHSyn_SetVolume(sceCslCtx *context, u_int index, u_short volume);
u_short sceHSyn_GetVolume(sceCslCtx *context, u_int index);
int sceHSyn_AllNoteOff(sceCslCtx *context, u_int index);
int sceHSyn_AllSoundOff(sceCslCtx *context, u_int index);
int sceHSyn_ResetAllControler(sceCslCtx *context, u_int index);

#define sceHSyn_NumCore     2
#define sceHSyn_NumVoice    24
/* the state of a voice: bits 0-3 the port, bits 4-6 the state, bit 7 valid */
#define sceHSyn_VoiceStat_Free      (0 << 4)
#define sceHSyn_VoiceStat_Pending   (1 << 4)
#define sceHSyn_VoiceStat_KeyOn     (2 << 4)
#define sceHSyn_VoiceStat_KeyOff    (3 << 4)
typedef struct {
	int pendingVoiceCount;
	int workVoiceCount;
	u_char voice_state[sceHSyn_NumCore][sceHSyn_NumVoice];
	u_short voice_env[sceHSyn_NumCore][sceHSyn_NumVoice];
} sceHSyn_VoiceStat;
#define sceHSyn_GetVoiceStat(x)     ((((int)(x)) & 0x80) ? (((int)(x)) & 0x70) : -1)
#define sceHSyn_GetVoiceCtrlPort(x) ((((int)(x)) & 0x80) ? (((int)(x)) & 0xf) : -1)
int sceHSyn_SetVoiceStatBuffer(sceHSyn_VoiceStat *buffer);

typedef struct {
	int core;
#define SCEHS_REV_MODE_OFF          0
#define SCEHS_REV_MODE_ROOM         1
#define SCEHS_REV_MODE_STUDIO_A     2
#define SCEHS_REV_MODE_STUDIO_B     3
#define SCEHS_REV_MODE_STUDIO_C     4
#define SCEHS_REV_MODE_HALL         5
#define SCEHS_REV_MODE_SPACE        6
#define SCEHS_REV_MODE_ECHO         7
#define SCEHS_REV_MODE_DELAY        8
#define SCEHS_REV_MODE_PIPE         9
#define SCEHS_REV_MODE_MAX          10
#define SCEHS_REV_MODE_CLEAR_WA     (1 << 8)
	int mode;
	short depth_L, depth_R;
	int delay;
	int feedback;
	short vol_l, vol_r;
} sceHSyn_EffectAttr;
int sceHSyn_SetEffectAttr(sceHSyn_EffectAttr *settings);

typedef struct {
#define sceHSynChStat_KeyOn     (1 << 0)
#define sceHSynChStat_Hold      (1 << 1)
#define sceHSynChStat_KeyOff    (1 << 2)
	u_char ch[16];
} sceHSynChStat;
int sceHSyn_GetChStat(sceCslCtx *context, u_int index, sceHSynChStat *status);

#define sceHSynOutputMode_Mono      0
#define sceHSynOutputMode_Stereo    1
int sceHSyn_SetOutputMode(int value);

/* a log of the calls to LIBSD */
#define sceHSyn_SdCall_inProcess        0x80000000
#define sceHSyn_sceSdInit               0
#define sceHSyn_sceSdSetParam           1
#define sceHSyn_sceSdGetParam           2
#define sceHSyn_sceSdSetSwitch          3
#define sceHSyn_sceSdGetSwitch          4
#define sceHSyn_sceSdSetAddr            5
#define sceHSyn_sceSdGetAddr            6
#define sceHSyn_sceSdSetCoreAttr        7
#define sceHSyn_sceSdGetCoreAttr        8
#define sceHSyn_sceSdNote2Pitch         9
#define sceHSyn_sceSdPitch2Note         10
#define sceHSyn_sceSdProcBatch          11
#define sceHSyn_sceSdProcBatchEx        12
#define sceHSyn_sceSdVoiceTrans         13
#define sceHSyn_sceSdBlockTrans         14
#define sceHSyn_sceSdVoiceTransStatus   15
#define sceHSyn_sceSdBlockTransStatus   16
#define sceHSyn_sceSdSetTransCallback   17
#define sceHSyn_sceSdSetIRQCallback     18
#define sceHSyn_sceSdSetEffectAttr      19
#define sceHSyn_sceSdGetEffectAttr      20
#define sceHSyn_sceSdClearEffectWorkArea 21
typedef struct {
	u_int func;
	u_int retVal;
	u_int arg[5];
} sceHSyn_SdCall;
typedef struct {
	u_int infoBlkNum;
	u_int readIndex;
	u_int writeIndex;
	sceHSyn_SdCall sdCall[0];
} sceHSyn_DebugInfo;
int sceHSyn_SetDebugInfoBuffer(sceHSyn_DebugInfo *log);

int sceHSyn_SESetMaxVoices(u_char limit);
int sceHSyn_SEAllNoteOff(sceCslCtx *context, u_int index);
int sceHSyn_SEAllSoundOff(sceCslCtx *context, u_int index);
int sceHSyn_SERetrieveVoiceNumberByID(sceCslCtx *context, u_int index, u_int id, char *numbers, char limit);
int sceHSyn_SERetrieveAllSEMsgIDs(sceCslCtx *context, u_int index, u_int *ids, int limit);
int sceHSyn_MSGetVoiceStateByID(sceCslCtx *context, u_int index, u_char id, u_char *status, char limit);
int sceHSyn_MSGetVoiceEnvelopeByID(sceCslCtx *context, u_int index, u_char id, u_short *levels, char limit);

#endif
