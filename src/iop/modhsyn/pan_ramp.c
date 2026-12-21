/* modhsyn: Stereo gains and pan interpolation. */

#include "hsyn.h"

void pan_gains(StereoGain *gain, int surround, char position)
{
	int pan;

	gain->left = gain->right = MIDI_UNITY;
	if (hsyn_force_mono)
		return;
	pan = position;
	if (surround) {
		if (pan < -MIDI_UNITY)
			pan += PAN_SPAN;
		else if (pan > MIDI_DATA_MAX)
			pan -= PAN_SPAN;
		if (pan < 0)
			pan = -pan;
	} else {
		if (pan > MIDI_DATA_MAX)
			pan = MIDI_DATA_MAX;
		if (pan < -MIDI_UNITY)
			pan = -MIDI_UNITY;
	}
	if (pan == 0)
		gain->right = 0;
	else if (pan >= MIDI_DATA_MAX)
		gain->left = 0;
	else if (pan < MIDI_PAN_CENTER)
		gain->right = (u_char)(pan * 2);
	else if (pan > MIDI_PAN_CENTER)
		gain->left = (u_char)((MIDI_UNITY - pan) * 2);
}

int advance_pan_ramp(Voice *voice)
{
	PanRamp *ramp = &voice->pan_ramp;
	int pan;

	if (ramp->state == RAMP_ACTIVE) {
		if (ramp->elapsed >= ramp->duration) {
			ramp->elapsed = 0;
			if (ramp->repeats && !--ramp->repeats) {
				if (ramp->reverse) {
					ramp->repeats = 1;
					ramp->reverse = 0;
					ramp->duration = ramp->tail;
				} else {
					ramp->repeats = -1;
					ramp->elapsed = ramp->duration;
				}
			}
		}
		if (ramp->elapsed < ramp->duration) {
			pan = ramp->start + ramp->step * ramp->elapsed;
			if (pan > MIDI_DATA_MAX * PAN_UNIT)
				pan -= PAN_SPAN * PAN_UNIT;
			else if (pan < -MIDI_UNITY * PAN_UNIT + 1)
				pan += PAN_SPAN * PAN_UNIT;
			ramp->current = pan;
			pan /= PAN_UNIT;
		} else {
			ramp->state = RAMP_DONE;
			ramp->current = ramp->target * PAN_UNIT;
			pan = ramp->target;
		}
		ramp->elapsed++;
		pan_gains(&ramp->gain, voice->pan_mode, pan);
	}
	return 0;
}

int reset_pan_ramp(Voice *voice)
{

	voice->pan_ramp.state = RAMP_IDLE;
	voice->pan_ramp.direction = -1;
	voice->pan_ramp.current = 0;
	voice->pan_ramp.start = 0;
	voice->pan_ramp.target = 0;
	voice->pan_ramp.step = 0;
	voice->pan_ramp.duration = 0;
	voice->pan_ramp.repeats = 0;
	voice->pan_ramp.reverse = 0;
	voice->pan_ramp.elapsed = 0;
	voice->pan_ramp.tail = 0;
	voice->pan_ramp.gain.left = MIDI_UNITY;
	voice->pan_ramp.gain.right = MIDI_UNITY;
	voice->pan_ramp.in_phase = 1;
	return 0;
}

#define PAN_CYCLE 256
#define PAN_FORWARD 1
#define PAN_BACKWARD 2
#define PAN_STOP 4
#define PAN_COMMAND(op, flags) (((op) << 12) | (flags))

static int pan_commands[] = { PAN_COMMAND(ROTATE_RIGHT, PAN_FORWARD), PAN_COMMAND(ROTATE_LEFT, PAN_BACKWARD),
	PAN_COMMAND(STOP_ROTATION, PAN_STOP), PAN_COMMAND(ROTATE_RIGHT_TO, PAN_FORWARD),
	PAN_COMMAND(ROTATE_LEFT_TO, PAN_BACKWARD), PAN_COMMAND(STOP_AT_POSITION, PAN_STOP), PAN_COMMAND(6, 0), -1, -1,
	-1, -1, -1, PAN_COMMAND(PAN_RIGHT_TO, PAN_FORWARD), PAN_COMMAND(PAN_LEFT_TO, PAN_BACKWARD) };

#define PAN_DISTANCE(distance, start, end, full_turn)   \
    {                                                   \
        int from = (start);                             \
        int to = (end);                                 \
        if (from < 0)                                   \
            from += PAN_CYCLE;                          \
        if (to < 0)                                     \
            to += PAN_CYCLE;                            \
        distance = to - from;                           \
        if (distance < 0)                               \
            distance += PAN_CYCLE;                      \
        else if (!(distance))                           \
            distance = (full_turn);                     \
    }

int start_pan_ramp(Voice *voice, u_int command, u_int duration, u_int repeats, char position, u_int extra)
{
	PanRamp *ramp = &voice->pan_ramp;
	int ticks = 1, step = 1, start, distance;
	int restart = 1;
	int remaining;
	char current, target;

	if (command > PAN_LEFT_TO)
		return -1;
	start = (voice->balance + MIDI_PAN_CENTER) * PAN_UNIT;
	current = voice->balance + MIDI_PAN_CENTER;
	if (ramp->state == RAMP_ACTIVE || ramp->state == RAMP_DONE) {
		start = ramp->current;
		current = start / PAN_UNIT;
	}
	target = current;
	if (duration) {
		ticks = (duration << TIME_FRAC_BITS) / tick_period;
		step = PAN_SPAN * PAN_UNIT / ticks; /* NOTE: bug: a short duration can give zero ticks. */
	}
	switch (command) {
	case ROTATE_LEFT:
		step = -step;
		/* fall through */
	case ROTATE_RIGHT:
		ramp->repeats = repeats;
		ramp->reverse = 0;
		break;
	case ROTATE_RIGHT_TO:
		ramp->repeats = repeats;
		target = position;
		PAN_DISTANCE(distance, current, target, PAN_CYCLE);
		ramp->tail = distance * PAN_UNIT / step;
		ramp->reverse = 1;
		break;
	case ROTATE_LEFT_TO:
		ramp->repeats = repeats;
		target = position;
		PAN_DISTANCE(distance, current, target, PAN_CYCLE);
		distance = PAN_CYCLE - distance;
		ramp->tail = distance * PAN_UNIT / step;
		step = -step;
		ramp->reverse = 1;
		break;
	case PAN_RIGHT_TO:
		ramp->repeats = 1;
		target = position;
		PAN_DISTANCE(distance, current, target, PAN_CYCLE);
		step = distance * PAN_UNIT / ticks;
		ramp->tail = ticks;
		ramp->reverse = 0;
		break;
	case PAN_LEFT_TO:
		ramp->repeats = 1;
		target = position;
		PAN_DISTANCE(distance, current, target, 0);
		distance = PAN_CYCLE - distance;
		if (!distance)
			distance = PAN_CYCLE;
		step = distance * PAN_UNIT / ticks;
		step = -step;
		ramp->tail = ticks;
		ramp->reverse = 0;
		break;
	case STOP_ROTATION:
		restart = 0;
		ramp->target = voice->balance + MIDI_PAN_CENTER;
		ramp->repeats = 1;
		ramp->reverse = 0;
		break;
	case STOP_AT_POSITION:
		restart = 0;
		PAN_DISTANCE(distance, voice->balance + MIDI_PAN_CENTER, position, PAN_CYCLE);
		step = ramp->step;
		if (ramp->direction & PAN_BACKWARD) {
			distance = PAN_CYCLE - distance;
			if (!distance)
				distance = PAN_CYCLE;
			step = -step;
		}
		remaining = distance * PAN_UNIT / step;
		ramp->target = position;
		if (ramp->tail < remaining) {
			ramp->duration = remaining;
			ramp->reverse = 0;
		} else {
			ramp->tail = remaining;
			ramp->reverse = 1;
		}
		ramp->repeats = 1;
		break;
	default:
		return -1;
	}
	if (restart) {
		ramp->state = RAMP_ACTIVE;
		ramp->direction = pan_commands[command];
		ramp->start = start;
		ramp->target = target;
		ramp->step = step;
		ramp->duration = ticks;
		ramp->elapsed = 0;
		ramp->gain.left = voice->gain_left;
		ramp->gain.right = voice->gain_right;
		ramp->in_phase = voice->in_phase;
	}
	return 0;
}
