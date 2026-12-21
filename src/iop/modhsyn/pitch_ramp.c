/* modhsyn: Pitch interpolation for sound effects. */

#include "hsyn.h"

int advance_pitch_ramp(Ramp *ramp)
{
	if (ramp->state == RAMP_ACTIVE) {
		if (ramp->elapsed < ramp->duration) {
			ramp->current = ramp->start + ((ramp->step * ramp->elapsed) >> 8);
			ramp->elapsed++;
		} else {
			ramp->current = ramp->start + ramp->delta;
			ramp->state = RAMP_DONE;
			ramp->elapsed++;
		}
	}
	return 0;
}

int reset_pitch_ramp(Voice *voice)
{

	voice->pitch_ramp.state = RAMP_IDLE;
	voice->pitch_ramp.current = voice->pitch_ramp.start = 0;
	voice->pitch_ramp.delta = 0;
	voice->pitch_ramp.step = 0;
	voice->pitch_ramp.duration = 0;
	voice->pitch_ramp.elapsed = 0;
	return 0;
}

int start_pitch_ramp(Voice *voice, u_int duration, u_short cents, int command)
{
	int ticks = (duration << TIME_FRAC_BITS) / tick_period - 1;
	u_short delta = cents * MIDI_UNITY / CENTS_PER_SEMITONE;
	int step;

	if (ticks <= 0)
		ticks = 1;
	step = (delta << 8) / ticks;
	if (command == PITCH_FALL) {
		step = -step;
		delta = -delta;
	}
	voice->pitch_ramp.step = step;
	voice->pitch_ramp.start = voice->pitch_ramp.current;
	voice->pitch_ramp.delta = delta;
	voice->pitch_ramp.duration = ticks;
	voice->pitch_ramp.elapsed = 1;
	voice->pitch_ramp.state = RAMP_ACTIVE;
	return 0;
}
