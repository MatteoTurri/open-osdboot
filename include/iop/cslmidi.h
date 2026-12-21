/* cslmidi: the MIDI streams of the Component Sound Library, written by the
   sequencer and read by the synthesizer, and the extra messages of MODHSYN. */

#ifndef IOP_CSLMIDI_H
#define IOP_CSLMIDI_H

#include <types.h>

typedef struct {
	u_int buffsize;             /* the size of the stream, header included */
	u_int validsize;            /* the bytes written to data */
	u_char data[0];
} sceCslMidiStream;

/* Messages for the synthesizer only: status, command, then the data. */
#define sceCslMidiHsStatusEx1       0xf9    /* a channel, then a value for its next note */
#define sceCslMidiHsStatusEx2       0xfd    /* a channel, a note, its key id, then a value */
#define sceCslMidiHsCmdExpression   0x00
#define sceCslMidiHsCmdPanpot       0x01
#define sceCslMidiHsCmdPitchBend    0x02
#define sceCslMidiHsCmdNoteCtrl     0x10    /* Ex2: key on, or key off with velocity 0 */
#define sceCslMidiHsCtrlAllKey      (1 << 4) /* Ex2: in the channel byte, every note */
#define sceCslMidiHsKIdAll          0x7f    /* Ex2: every key id */

#endif
