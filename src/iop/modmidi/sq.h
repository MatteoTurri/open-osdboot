/* The .sq file: songs and MIDI sequences. Offsets marked FOFST count from
   the top of the file, COFST from the top of their chunk, POFST from the
   field itself. */
#ifndef MODMIDI_SQ_H
#define MODMIDI_SQ_H

/* sceSeqMidiCompBlock.compOption */
#define SCESQ_COMP_KEYON2POLY       0x0001  /* poly pressure carries compacted note-ons */

/* sceSeqMidiDataBlock.sequenceDataOffset of a sequence without a compression block */
#define SCESQ_NOCOMPBLOCK           6

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Song' */
	unsigned int chunkSize;
	unsigned int maxSongNumber;
	unsigned int songOffsetAddr[0];     /* COFST */
} sceSeqSongChunk;

typedef struct {
	unsigned short compOption;
	unsigned short compTableSize;
	unsigned char compTable[0];
} sceSeqMidiCompBlock;

typedef struct {
	unsigned int sequenceDataOffset;    /* POFST */
	unsigned short Division;            /* ticks per quarter note */
	sceSeqMidiCompBlock compBlock[0];   /* absent in some sequences */
} sceSeqMidiDataBlock;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Midi' */
	unsigned int chunkSize;
	unsigned int maxMidiNumber;
	unsigned int midiOffsetAddr[0];     /* COFST */
} sceSeqMidiChunk;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Sequ' */
	unsigned int chunkSize;
	unsigned int fileSize;
	unsigned int songChunkAddr;         /* FOFST, each -1 if absent */
	unsigned int midiChunkAddr;
	unsigned int seSequenceChunkAddr;
	unsigned int seSongChunkAddr;
} sceSeqHeaderChunk;

typedef struct {
	unsigned int Creator;               /* 'SCEI' */
	unsigned int Type;                  /* 'Vers' */
	unsigned int chunkSize;
	unsigned short reserved;
	unsigned char versionMajor;
	unsigned char versionMinor;
} sceSeqVersionChunk;

#endif
