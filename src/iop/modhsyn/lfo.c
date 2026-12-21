/* modhsyn: Low-frequency oscillators for pitch and volume modulation. */

#include "hsyn.h"

#define LFO_HALF (LFO_CYCLE / 2)
#define LFO_PEAK (LFO_CYCLE / 4)
/* Either LFO's trigger bits, so the tests serve both */
#define LFO_KEYON (SCEHD_LFO_PITCH_KEYON | SCEHD_LFO_PITCH_BOTH | SCEHD_LFO_AMP_KEYON | SCEHD_LFO_AMP_BOTH)
#define LFO_KEYOFF (SCEHD_LFO_PITCH_KEYOFF | SCEHD_LFO_PITCH_BOTH | SCEHD_LFO_AMP_KEYOFF | SCEHD_LFO_AMP_BOTH)
#define LFO_ENABLED (PITCH_LFO_MASK | VOLUME_LFO_MASK)

enum {
	LFO_IDLE,
	LFO_DELAY,
	LFO_FADE_IN,
	LFO_PLAYING,
	LFO_HOLD,
	LFO_FADE_OUT,
	LFO_DONE
};

/* clang-format off */
static short sine_wave[] = {
	0, 1029, 2057, 3083, 4106, 5125, 6139, 7147, 8148, 9141,
	10125, 11099, 12062, 13013, 13951, 14875, 15785, 16679, 17557, 18417,
	19259, 20083, 20886, 21669, 22430, 23169, 23886, 24578, 25247, 25891,
	26509, 27100, 27666, 28203, 28713, 29195, 29648, 30072, 30465, 30829,
	31163, 31465, 31737, 31977, 32186, 32363, 32508, 32621, 32702, 32750,
	32767, 32750, 32702, 32621, 32508, 32363, 32186, 31977, 31737, 31465,
	31163, 30829, 30465, 30072, 29648, 29195, 28713, 28203, 27666, 27100,
	26509, 25891, 25247, 24578, 23886, 23169, 22430, 21669, 20886, 20083,
	19259, 18417, 17557, 16679, 15785, 14875, 13951, 13013, 12062, 11099,
	10125, 9141, 8148, 7147, 6139, 5125, 4106, 3083, 2057, 1029,
	0, -1029, -2057, -3083, -4106, -5125, -6139, -7147, -8148, -9141,
	-10125, -11099, -12062, -13013, -13951, -14875, -15785, -16679, -17557, -18417,
	-19259, -20083, -20886, -21669, -22430, -23169, -23886, -24578, -25247, -25891,
	-26509, -27100, -27666, -28203, -28713, -29195, -29648, -30072, -30465, -30829,
	-31163, -31465, -31737, -31977, -32186, -32363, -32508, -32621, -32702, -32750,
	-32767, -32750, -32702, -32621, -32508, -32363, -32186, -31977, -31737, -31465,
	-31163, -30829, -30465, -30072, -29648, -29195, -28713, -28203, -27666, -27100,
	-26509, -25891, -25247, -24578, -23886, -23169, -22430, -21669, -20886, -20083,
	-19259, -18417, -17557, -16679, -15785, -14875, -13951, -13013, -12062, -11099,
	-10125, -9141, -8148, -7147, -6139, -5125, -4106, -3083, -2057, -1029,
};
/* clang-format on */

short saw_up(Oscillator *osc, int wrapped)
{
	return (osc->phase - LFO_HALF) >> 1;
}

short saw_down(Oscillator *osc, int wrapped)
{
	int phase = LFO_CYCLE - 1 - osc->phase;

	return (phase - LFO_HALF) >> 1;
}

short triangle_wave(Oscillator *osc, int wrapped)
{
	int phase = osc->phase;

	if (phase >= 3 * LFO_PEAK)
		phase -= LFO_CYCLE;
	else if (phase > LFO_PEAK)
		phase = LFO_HALF - phase;
	return phase;
}

short square_wave(Oscillator *osc, int wrapped)
{
	return osc->phase >= LFO_HALF ? LFO_PEAK : -LFO_PEAK;
}

short sampled_wave(Oscillator *osc, int wrapped)
{
	u_int position = osc->phase * osc->length;
	u_int index = position >> 16;
	int sample = osc->samples[index++];

	if (index >= osc->length)
		index = 0;
	sample += ((osc->samples[index] - sample) * (int)(position & 0xffff)) >> 16;
	return sample / 2;
}

short random_wave(Oscillator *osc, int wrapped)
{
	int sample;

	if (wrapped)
		sample = random_sample() >> 2;
	else
		sample = osc->sample;
	return sample;
}

short advance_lfo(Oscillator *osc)
{
	int wrapped = 0;
	int state = osc->state;
	short sample = 0;

	if (state && state < LFO_DONE) {
		if (state >= LFO_FADE_IN) {
			int phase = osc->phase + osc->increment;

			if (phase >= LFO_CYCLE) {
				phase -= LFO_CYCLE;
				wrapped = 1;
			}
			osc->phase = phase;
			sample = osc->wave(osc, wrapped);
		}
		switch (state) {
		case LFO_DELAY:
			if (!--osc->remaining) {
				if (osc->gain_step) {
					state = LFO_FADE_IN;
					osc->gain = 0;
				} else {
					state = LFO_PLAYING;
				}
				osc->state = state;
			}
			break;
		case LFO_FADE_IN:
			sample = sample * osc->gain / LFO_CYCLE;
			osc->gain += osc->gain_step;
			if (osc->gain >= LFO_CYCLE)
				osc->state = LFO_PLAYING;
			break;
		case LFO_PLAYING:
			break;
		case LFO_HOLD:
			if (!--osc->remaining) {
				if (osc->gain_step) {
					osc->gain = LFO_CYCLE;
					state = LFO_FADE_OUT;
				} else {
					state = LFO_DONE;
				}
				osc->state = state;
			}
			break;
		case LFO_FADE_OUT:
			sample = sample * osc->gain / LFO_CYCLE;
			osc->gain -= osc->gain_step;
			if (osc->gain <= 0)
				osc->state = LFO_DONE;
			break;
		}
	}
	osc->sample = sample;
	return sample;
}

void start_lfo(Oscillator *osc)
{
	if (osc->delay) {
		osc->state = LFO_DELAY;
		osc->remaining = osc->delay;
	} else if (osc->gain_step) {
		osc->state = LFO_FADE_IN;
		osc->gain = 0;
	} else {
		osc->state = LFO_PLAYING;
	}
}

void init_lfo(Oscillator *osc, const sceHardSynthProgramParam *program, const sceHSynUserLfoWave *table, int count,
    u_char flags, u_short delay, u_short fade, u_int interval, int volume)
{
	u_char wave;
	u_int ticks, period;

	osc->on_release = 0;
	osc->state = LFO_IDLE;
	osc->sample = 0;
	if (!(flags & LFO_ENABLED))
		return;
	osc->samples = NULL;
	wave = volume ? program->progLfoWave2 : program->progLfoWave;
	if (wave & SCEHD_LFO_USER) {
		/* Only the high bit of the wave selector is used as the table ID. */
		u_char id = wave & SCEHD_LFO_USER;
		int i;

		for (i = 0; i < count; i++, table++) {
			if (table->id == id) {
				osc->samples = table->wave;
				osc->length = table->waveLen;
				osc->wave = sampled_wave;
				break;
			}
		}
		if (!osc->samples && !osc->length) /* NOTE: bug: a stale length can hide a missing wave. */
			return;
	} else {
		switch (wave) {
		case SCEHD_LFO_NON:
			return;
		case SCEHD_LFO_SAWUP:
			osc->wave = saw_up;
			break;
		case SCEHD_LFO_SAWDOWN:
			osc->wave = saw_down;
			break;
		case SCEHD_LFO_TRIANGLE:
			osc->wave = triangle_wave;
			break;
		case SCEHD_LFO_SQUEARE:
			osc->wave = square_wave;
			break;
		case SCEHD_LFO_NOISE:
			osc->wave = random_wave;
			break;
		case SCEHD_LFO_SIN:
			osc->samples = sine_wave;
			osc->length = sizeof(sine_wave) / sizeof(sine_wave[0]);
			osc->wave = sampled_wave;
			break;
		default:
			return;
		}
	}
	osc->delay = ((delay << TIME_FRAC_BITS) + interval / 2) / interval;
	ticks = (fade << TIME_FRAC_BITS) + interval / 2;
	ticks /= interval;
	if (ticks) {
		ticks = LFO_CYCLE / ticks;
		if (!ticks)
			ticks = 1;
	}
	osc->gain_step = ticks;
	if (volume) {
		osc->phase = program->progLfoPhaseRandom2 << 8;
		osc->phase = osc->phase * random_sample() / LFO_CYCLE;
		osc->phase += program->progLfoStartPhase2 << 8;
		period = program->progLfoFreq2 << TIME_FRAC_BITS;
	} else {
		osc->phase = program->progLfoPhaseRandom << 8;
		osc->phase = osc->phase * random_sample() / LFO_CYCLE;
		osc->phase += program->progLfoStartPhase << 8;
		period = program->progLfoFreq << TIME_FRAC_BITS;
	}
	if (osc->phase < 0)
		osc->phase += LFO_CYCLE;
	else if (osc->phase >= LFO_CYCLE)
		osc->phase -= LFO_CYCLE;
	period += interval / 2;
	period /= interval;
	osc->increment = LFO_CYCLE / period; /* NOTE: bug: short periods can round to zero ticks. */
	if (flags & LFO_KEYOFF)
		osc->on_release = 1;
	if (flags & LFO_KEYON)
		start_lfo(osc);
}

void release_lfo(Oscillator *osc)
{
	if (osc->on_release) {
		switch (osc->state) {
		case LFO_IDLE:
			start_lfo(osc);
			break;
		case LFO_FADE_IN:
		case LFO_PLAYING:
			if (osc->delay) {
				osc->state = LFO_HOLD;
				osc->remaining = osc->delay;
			} else if (osc->gain_step) {
				osc->state = LFO_FADE_OUT;
				osc->gain = LFO_CYCLE;
			} else {
				osc->state = LFO_DONE;
			}
			break;
		case LFO_DELAY:
			osc->state = LFO_DONE;
			break;
		default:
			osc->state = LFO_DONE;
			break;
		}
	}
}

void init_sesq_lfo(Oscillator *osc, const sceHardSynthSeTimbreNoteBlock *timbre, const sceHSynUserLfoWave *table,
    int count, u_char flags, u_short delay, u_short fade, u_int interval, int volume)
{
	u_char wave;
	u_int ticks, period;

	osc->on_release = 0;
	osc->state = LFO_IDLE;
	osc->sample = 0;
	if (!(flags & LFO_ENABLED))
		return;
	osc->samples = NULL;
	wave = volume ? timbre->seTimbreNoteAmpLfoWave : timbre->seTimbreNotePitchLfoWave;
	if (wave & SCEHD_LFO_USER) {
		/* Only the high bit of the wave selector is used as the table ID. */
		u_char id = wave & SCEHD_LFO_USER;
		int i;

		for (i = 0; i < count; i++, table++) {
			if (table->id == id) {
				osc->samples = table->wave;
				osc->length = table->waveLen;
				osc->wave = sampled_wave;
				break;
			}
		}
		if (!osc->samples && !osc->length) /* NOTE: bug: a stale length can hide a missing wave. */
			return;
	} else {
		switch (wave) {
		case SCEHD_LFO_NON:
			return;
		case SCEHD_LFO_SAWUP:
			osc->wave = saw_up;
			break;
		case SCEHD_LFO_SAWDOWN:
			osc->wave = saw_down;
			break;
		case SCEHD_LFO_TRIANGLE:
			osc->wave = triangle_wave;
			break;
		case SCEHD_LFO_SQUEARE:
			osc->wave = square_wave;
			break;
		case SCEHD_LFO_NOISE:
			osc->wave = random_wave;
			break;
		case SCEHD_LFO_SIN:
			osc->samples = sine_wave;
			osc->length = sizeof(sine_wave) / sizeof(sine_wave[0]);
			osc->wave = sampled_wave;
			break;
		default:
			return;
		}
	}
	osc->delay = ((delay << TIME_FRAC_BITS) + interval / 2) / interval;
	ticks = (fade << TIME_FRAC_BITS) + interval / 2;
	ticks /= interval;
	if (ticks) {
		ticks = LFO_CYCLE / ticks;
		if (!ticks)
			ticks = 1;
	}
	osc->gain_step = ticks;
	if (volume) {
		osc->phase = timbre->seTimbreNoteAmpLfoRandomPhase << 8;
		osc->phase = osc->phase * random_sample() / LFO_CYCLE;
		osc->phase += timbre->seTimbreNoteAmpLfoStartPhase << 8;
		period = timbre->seTimbreNoteAmpLfoCycle << TIME_FRAC_BITS;
	} else {
		osc->phase = timbre->seTimbreNotePitchLfoRandomPhase << 8;
		osc->phase = osc->phase * random_sample() / LFO_CYCLE;
		osc->phase += timbre->seTimbreNotePitchLfoStartPhase << 8;
		period = timbre->seTimbreNotePitchLfoCycle << TIME_FRAC_BITS;
	}
	if (osc->phase < 0)
		osc->phase += LFO_CYCLE;
	else if (osc->phase >= LFO_CYCLE)
		osc->phase -= LFO_CYCLE;
	period += interval / 2;
	period /= interval;
	osc->increment = LFO_CYCLE / period; /* NOTE: bug: short periods can round to zero ticks. */
	if (flags & LFO_KEYOFF)
		osc->on_release = 1;
	if (flags & LFO_KEYON)
		start_lfo(osc);
}
