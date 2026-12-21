/* modhsyn: Volume interpolation for sound effects. */

#include "hsyn.h"

int advance_volume_ramp(Voice *voice)
{
	Ramp *ramp = &voice->volume_ramp;

	if (ramp->state == RAMP_ACTIVE) {
		if (ramp->elapsed < ramp->duration) {
			ramp->current = ramp->start + ((ramp->step * ramp->elapsed) >> 16);
			ramp->elapsed++;
		} else {
			ramp->current = ramp->start + ramp->delta;
			ramp->state = RAMP_DONE;
			ramp->elapsed++;
		}
	}
	return 0;
}

int reset_volume_ramp(Voice *voice)
{

	voice->volume_ramp.state = RAMP_IDLE;
	voice->volume_ramp.current = voice->volume_ramp.start = 0;
	voice->volume_ramp.delta = 0;
	voice->volume_ramp.step = 0;
	voice->volume_ramp.duration = 0;
	voice->volume_ramp.elapsed = 0;
	return 0;
}

int start_volume_ramp(Voice *voice, u_int duration, u_char velocity)
{
	Channel *channel = voice->channel;
	sceHSynEnv *env = channel->env;
	int ticks = (duration << TIME_FRAC_BITS) / tick_period;
	u_int target;
	int level;
	int delta;

	if (--ticks <= 0)
		ticks = 1;
	level = velocity * apply_velocity_curve(velocity, voice->curve, env->velocityMapTbl, env->velocityMapNum);
	target = (u_int)(level * (channel->volume * channel->expression)) >> 14;
	delta = (u_short)target - (voice->volume + voice->volume_ramp.current);
	voice->volume_ramp.step = (delta << 16) / ticks;
	voice->volume_ramp.start = voice->volume_ramp.current;
	voice->volume_ramp.delta = delta;
	voice->volume_ramp.duration = ticks;
	voice->volume_ramp.elapsed = 1;
	voice->volume_ramp.state = RAMP_ACTIVE;
	return 0;
}
