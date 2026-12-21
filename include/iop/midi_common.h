/* MIDI messages: the status bytes and controllers that MODMIDI, MODHSYN and
   OSDSDRDRV handle. */

#ifndef IOP_MIDI_COMMON_H
#define IOP_MIDI_COMMON_H

#define MIDI_UNSET 0xff
#define MIDI_HIGH_BIT 0x80
#define MIDI_PAN_CENTER 64
#define MIDI_DATA_MAX 127
#define MIDI_UNITY 128
#define MIDI_CHANNELS 16
#define MIDI_CHANNEL_MASK 0x0f
#define MIDI_STATUS_MASK 0xf0

#define MIDI_NOTE_OFF 0x80
#define MIDI_NOTE_ON 0x90
#define MIDI_POLY_PRESSURE 0xa0
#define MIDI_CONTROL 0xb0
#define MIDI_PROGRAM 0xc0
#define MIDI_PRESSURE 0xd0
#define MIDI_PITCH 0xe0
#define MIDI_SYSEX 0xf0
#define MIDI_END_SYSEX 0xf7
#define MIDI_META 0xff

#define META_END_TRACK 0x2f
#define META_TEMPO 0x51

#define CC_BANK 0
#define CC_MODULATION 1
#define CC_BREATH 2
#define CC_PORTAMENTO_TIME 5
#define CC_DATA_MSB 6
#define CC_VOLUME 7
#define CC_PAN 10
#define CC_EXPRESSION 11
#define CC_DATA_LSB 38
#define CC_SUSTAIN 64
#define CC_PORTAMENTO 65
#define CC_PORTAMENTO_CONTROL 84
#define CC_NRPN_LSB 98
#define CC_NRPN_MSB 99
#define CC_ALL_SOUND_OFF 120
#define CC_RESET_CONTROLLERS 121
#define CC_ALL_NOTES_OFF 123

#endif
