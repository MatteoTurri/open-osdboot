/* The .hd file: the header of a sound bank, whose .bd body holds the
   waveforms. Offsets marked FOFST count from the top of the file, COFST from
   the top of their chunk, POFST from the field itself. */
#ifndef MODHSYN_HD_H
#define MODHSYN_HD_H

#include <types.h>

/* sceHardSynthProgramParam.progAttr */
#define SCEHD_ROUND_PAN             0x01    /* pans wrap round into reverse phase */

/* sceHardSynthProgramParam.progLfoWave, progLfoWave2 */
#define SCEHD_LFO_NON               0
#define SCEHD_LFO_SAWUP             1
#define SCEHD_LFO_SAWDOWN           2
#define SCEHD_LFO_TRIANGLE          3
#define SCEHD_LFO_SQUEARE           4
#define SCEHD_LFO_NOISE             5
#define SCEHD_LFO_SIN               6
#define SCEHD_LFO_USER              0x80

/* sceHardSynthSampleParam.sampleLfoAttr: what starts each LFO */
#define SCEHD_LFO_PITCH_KEYON       0x01
#define SCEHD_LFO_PITCH_KEYOFF      0x02
#define SCEHD_LFO_PITCH_BOTH        0x04
#define SCEHD_LFO_AMP_KEYON         0x10
#define SCEHD_LFO_AMP_KEYOFF        0x20
#define SCEHD_LFO_AMP_BOTH          0x40

/* sceHardSynthVagParam.vagAttribute */
#define SCEHD_VAG_1SHOT             0x00
#define SCEHD_VAG_LOOP              0x01

/* the ranges of sceHardSynthSplitBlock and sceHardSynthSampleParam */
#define SCEHD_CROSSFADE             0x80

/* sceHardSynthSampleParam.sampleSpuAttr */
#define SCEHD_SPU_DIRECTSEND_L      0x01
#define SCEHD_SPU_DIRECTSEND_R      0x02
#define SCEHD_SPU_EFFECTSEND_L      0x04
#define SCEHD_SPU_EFFECTSEND_R      0x08
#define SCEHD_SPU_CORE_0            0x10
#define SCEHD_SPU_CORE_1            0x20

typedef struct {
	unsigned int vagOffsetAddr;         /* FOFST in the body */
	unsigned short vagSampleRate;
	unsigned char vagAttribute;
	unsigned char dmy;
} sceHardSynthVagParam;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Vagi' */
	unsigned int chunkSize;
	unsigned int maxVagInfoNumber;
	unsigned int vagInfoOffsetAddr[0];  /* COFST */
} sceHardSynthVagInfoChunk;

typedef struct {
	unsigned short VagIndex;
	unsigned char velRangeLow;
	unsigned char velCrossFade;
	unsigned char velRangeHigh;
	char velFollowPitch;
	unsigned char velFollowPitchCenter;
	unsigned char velFollowPitchVelCurve;
	char velFollowAmp;
	unsigned char velFollowAmpCenter;
	unsigned char velFollowAmpVelCurve;
	unsigned char sampleBaseNote;
	char sampleDetune;
	char samplePanpot;
	unsigned char sampleGroup;
	unsigned char samplePriority;
	unsigned char sampleVolume;
	unsigned char dmy;
	unsigned short sampleAdsr1;
	unsigned short sampleAdsr2;
	char keyFollowAr;
	unsigned char keyFollowArCenter;
	char keyFollowDr;
	unsigned char keyFollowDrCenter;
	char keyFollowSr;
	unsigned char keyFollowSrCenter;
	char keyFollowRr;
	unsigned char keyFollowRrCenter;
	char keyFollowSl;
	unsigned char keyFollowSlCenter;
	unsigned short samplePitchLfoDelay;
	unsigned short samplePitchLfoFade;
	unsigned short sampleAmpLfoDelay;
	unsigned short sampleAmpLfoFade;
	unsigned char sampleLfoAttr;
	unsigned char sampleSpuAttr;
} sceHardSynthSampleParam;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Smpl' */
	unsigned int chunkSize;
	unsigned int maxSampleNumber;
	unsigned int sampleOffsetAddr[0];   /* COFST */
} sceHardSynthSampleChunk;

typedef struct {
	unsigned char velCurve;
	unsigned char velLimitLow;
	unsigned char velLimitHigh;
	unsigned char nSample;
	unsigned short sampleIndex[0];
} sceHardSynthSampleSetParam;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Sset' */
	unsigned int chunkSize;
	unsigned int maxSampleSetNumber;
	unsigned int sampleSetOffsetAddr[0]; /* COFST */
} sceHardSynthSampleSetChunk;

typedef struct {
	unsigned short sampleSetIndex;
	unsigned char splitRangeLow;
	unsigned char splitCrossFade;
	unsigned char splitRangeHigh;
	unsigned char splitNumber;
	unsigned short splitBendRangeLow;
	unsigned short splitBendRangeHigh;
	char keyFollowPitch;
	unsigned char keyFollowPitchCenter;
	char keyFollowAmp;
	unsigned char keyFollowAmpCenter;
	char keyFollowPan;
	unsigned char keyFollowPanCenter;
	unsigned char splitVolume;
	char splitPanpot;
	char splitTranspose;
	char splitDetune;
} sceHardSynthSplitBlock;

typedef struct {
	unsigned int splitBlockAddr;        /* POFST */
	unsigned char nSplit;
	unsigned char sizeSplitBlock;
	unsigned char progVolume;
	char progPanpot;
	char progTranspose;
	char progDetune;
	char keyFollowPan;
	unsigned char keyFollowPanCenter;
	unsigned char progAttr;
	unsigned char dmy;
	unsigned char progLfoWave;          /* pitch */
	unsigned char progLfoWave2;         /* amplitude */
	unsigned char progLfoStartPhase;
	unsigned char progLfoStartPhase2;
	unsigned char progLfoPhaseRandom;
	unsigned char progLfoPhaseRandom2;
	unsigned short progLfoFreq;
	unsigned short progLfoFreq2;
	short progLfoPitchDepth;
	short progLfoPitchDepth2;
	short progLfoMidiPitchDepth;
	short progLfoMidiPitchDepth2;
	char progLfoAmpDepth;
	char progLfoAmpDepth2;
	char progLfoMidiAmpDepth;
	char progLfoMidiAmpDepth2;
	sceHardSynthSplitBlock splitBlock[0];
} sceHardSynthProgramParam;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Prog' */
	unsigned int chunkSize;
	unsigned int maxProgramNumber;
	unsigned int programOffsetAddr[0];  /* COFST */
} sceHardSynthProgramChunk;

typedef struct {
	unsigned short VagIndex;
	unsigned char seTimbreNoteVelCurve;
	unsigned char seTimbreNoteVolume;
	char seTimbreNotePanpot;
	char seTimbreNoteTranspose;
	char seTimbreNoteDetune;
	unsigned char seTimbreNoteGroup;
	unsigned char seTimbreNoteGroupLimit;
	unsigned char seTimbreNotePriority;
	unsigned char dmy0;
	unsigned char dmy1;
	unsigned char seTimbreNoteAttr;
	unsigned char seTimbreNoteSpuAttr;
	unsigned short seTimbreNoteAdsr1;
	unsigned short seTimbreNoteAdsr2;
	unsigned char seTimbreNotePitchLfoWave;
	unsigned char seTimbreNoteAmpLfoWave;
	unsigned char seTimbreNotePitchLfoStartPhase;
	unsigned char seTimbreNoteAmpLfoStartPhase;
	unsigned char seTimbreNotePitchLfoRandomPhase;
	unsigned char seTimbreNoteAmpLfoRandomPhase;
	unsigned short seTimbreNotePitchLfoCycle;
	unsigned short seTimbreNoteAmpLfoCycle;
	short seTimbreNotePitchLfoDepth;
	short seTimbreNotePitchLfoDepth2;
	char seTimbreNoteAmpLfoDepth;
	char seTimbreNoteAmpLfoDepth2;
	unsigned short seTimbreNotePitchLfoDelay;
	unsigned short seTimbreNoteAmpLfoDelay;
	unsigned short seTimbreNotePitchLfoFade;
	unsigned short seTimbreNoteAmpLfoFade;
	char seTimbreNoteVelFollowPitch;
	char seTimbreNoteVelFollowAmp;
	unsigned char seTimbreNoteVelFollowPitchCenter;
	unsigned char seTimbreNoteVelFollowAmpCenter;
	unsigned char seTimbreNoteVelFollowPitchCurve;
	unsigned char seTimbreNoteVelFollowAmpCurve;
	unsigned char dmy;
	unsigned char seTimbreNoteLfoAttr;
} sceHardSynthSeTimbreNoteBlock;

typedef struct {
	unsigned int seTimbreNoteBlockAddr; /* POFST */
	unsigned char seTimbreNoteBlockSize;
	unsigned char seTimbreNoteStart;
	unsigned char seTimbreNoteEnd;
	unsigned char dmy;
	sceHardSynthSeTimbreNoteBlock seTimbreNoteBlock[0];
} sceHardSynthSeTimbreBlock;

typedef struct {
	unsigned int maxSeTimbreNumber;
	unsigned int seTimbreOffsetAddr[0]; /* COFST */
} sceHardSynthSeTimbreSetBlock;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Setb' */
	unsigned int chunkSize;
	unsigned int maxSeTimbreSetNumber;
	unsigned int seTimbreSetOffsetAddr[0]; /* COFST */
} sceHardSynthSeTimbreChunk;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Head' */
	unsigned int chunkSize;
	unsigned int headerSize;
	unsigned int bodySize;
	unsigned int programChunkAddr;      /* FOFST, each -1 if absent */
	unsigned int sampleSetChunkAddr;
	unsigned int sampleChunkAddr;
	unsigned int vagInfoChunkAddr;
	unsigned int seTimbreChunkAddr;
} sceHardSynthHeaderChunk;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Vers' */
	unsigned int chunkSize;
	unsigned short reserved; /* unused, but part of the layout */
	unsigned char versionMajor;
	unsigned char versionMinor;
} sceHardSynthVersionChunk;

#endif
