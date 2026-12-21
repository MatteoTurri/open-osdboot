/* libsd: conversions between notes and pitches. */

#include "sdpriv.h"

#define SEMITONES_PER_OCTAVE 12
#define FINE_STEPS 128
#define PITCH_BITS 14
#define UNITY_PITCH_BIT 12      /* 0x1000 plays at the sample rate */

/* the pitch of the twelve semitones of an octave, 0x8000 the first */
/* clang-format off */
static u_short NotePitchTable[SEMITONES_PER_OCTAVE] = {
	0x8000, 0x879c, 0x8fac, 0x9837, 0xa145, 0xaadc,
	0xb504, 0xbfc8, 0xcb2f, 0xd744, 0xe411, 0xf1a1,
};

/* the pitch of the 128 steps of a semitone */
static u_short FinePitchTable[FINE_STEPS] = {
	0x8000, 0x800e, 0x801d, 0x802c, 0x803b, 0x804a, 0x8058, 0x8067,
	0x8076, 0x8085, 0x8094, 0x80a3, 0x80b1, 0x80c0, 0x80cf, 0x80de,
	0x80ed, 0x80fc, 0x810b, 0x811a, 0x8129, 0x8138, 0x8146, 0x8155,
	0x8164, 0x8173, 0x8182, 0x8191, 0x81a0, 0x81af, 0x81be, 0x81cd,
	0x81dc, 0x81eb, 0x81fa, 0x8209, 0x8218, 0x8227, 0x8236, 0x8245,
	0x8254, 0x8263, 0x8272, 0x8282, 0x8291, 0x82a0, 0x82af, 0x82be,
	0x82cd, 0x82dc, 0x82eb, 0x82fa, 0x830a, 0x8319, 0x8328, 0x8337,
	0x8346, 0x8355, 0x8364, 0x8374, 0x8383, 0x8392, 0x83a1, 0x83b0,
	0x83c0, 0x83cf, 0x83de, 0x83ed, 0x83fd, 0x840c, 0x841b, 0x842a,
	0x843a, 0x8449, 0x8458, 0x8468, 0x8477, 0x8486, 0x8495, 0x84a5,
	0x84b4, 0x84c3, 0x84d3, 0x84e2, 0x84f1, 0x8501, 0x8510, 0x8520,
	0x852f, 0x853e, 0x854e, 0x855d, 0x856d, 0x857c, 0x858b, 0x859b,
	0x85aa, 0x85ba, 0x85c9, 0x85d9, 0x85e8, 0x85f8, 0x8607, 0x8617,
	0x8626, 0x8636, 0x8645, 0x8655, 0x8664, 0x8674, 0x8683, 0x8693,
	0x86a2, 0x86b2, 0x86c1, 0x86d1, 0x86e0, 0x86f0, 0x8700, 0x870f,
	0x871f, 0x872e, 0x873e, 0x874e, 0x875d, 0x876d, 0x877d, 0x878c,
};
/* clang-format on */

/*
 * Returns the pitch for note relative to center_note. The fine adjustments
 * add in 128ths of a semitone. Equal notes with fine == -center_fine give 0x1000.
 */
u_short sceSdNote2Pitch(u_short center_note, u_short center_fine, u_short note, short fine)
{
	int fine_step, fine_carry;
	int semitones;
	short offset;
	short octave;
	int octaves;
	u_int ret;

	fine_step = fine + center_fine;
	semitones = (short)(note + fine_step / FINE_STEPS - center_note);
	fine_carry = fine_step / FINE_STEPS;
	octaves = semitones / SEMITONES_PER_OCTAVE;
	octave = octaves - 2;
	offset = semitones - octaves * SEMITONES_PER_OCTAVE;
	fine_step -= fine_carry * FINE_STEPS;
	if (offset < 0 || (offset == 0 && fine_step < 0)) {
		offset += SEMITONES_PER_OCTAVE;
		octave = octaves - 3;
	}
	if (fine_step < 0) {
		offset--;
		offset += fine_carry;
		fine_step += (fine_carry + 1) * FINE_STEPS;
	}
	ret = (NotePitchTable[offset] * FinePitchTable[fine_step]) >> 16;
	if (octave < 0) {
		ret += 1 << (-octave - 1);
		ret >>= -octave;
	}
	return ret;
}

/* Returns the note in the high byte and the fine adjustment in the low
   byte. Adds center_fine before rounding to an even fine step. */
u_short sceSdPitch2Note(u_short center_note, u_short center_fine, u_short pitch)
{
	int bit = 0;
	int i;
	u_short semitone_index = 0;
	u_short fine_index = 0;
	u_short note;
	u_int fine;

	if (pitch >= (1 << PITCH_BITS))
		pitch = (1 << PITCH_BITS) - 1;
	for (i = 0; i < PITCH_BITS; i++)
		if ((pitch >> i) & 1)
			bit = i;
	pitch <<= 15 - bit;
	for (i = SEMITONES_PER_OCTAVE - 1; i >= 0; i--) {
		if (pitch >= NotePitchTable[i]) {
			semitone_index = i;
			break;
		}
	}
	pitch = ((u_int)pitch << 15) / NotePitchTable[semitone_index];
	for (i = FINE_STEPS - 1; i >= 0; i--) {
		if (pitch >= FinePitchTable[i]) {
			fine_index = i;
			break;
		}
	}
	fine_index += center_fine + 1;
	note = center_note + (bit - UNITY_PITCH_BIT) * SEMITONES_PER_OCTAVE + semitone_index + fine_index / FINE_STEPS;
	fine = fine_index % FINE_STEPS;
	return ((fine & 0x7e) + (note << 8)) & 0xfffe; /* redundant as written */
}
