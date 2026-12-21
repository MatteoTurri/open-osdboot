/* modhsyn: Velocity response curves and user-defined velocity maps. */

#include "hsyn.h"

#define CURVE_RANGE (MIDI_DATA_MAX - 1)
#define CURVE_UNIT 65536
#define CURVE_HALF (CURVE_UNIT / 2)
#define CURVE_QUARTER (CURVE_UNIT / 4)
#define CURVE_MASK 0x0f
#define CURVE_COUNT 10

int linear_depth(u_char velocity, u_char center)
{
	return (velocity - center) * CURVE_UNIT / CURVE_RANGE;
}

int reverse_depth(u_char velocity, u_char center)
{
	return (center - velocity) * CURVE_UNIT / CURVE_RANGE;
}

int quadratic_depth(u_char velocity, u_char center)
{
	int x = (velocity - 1) * CURVE_HALF / CURVE_RANGE;
	int y;
	x *= x;
	y = (center - 1) * CURVE_HALF / CURVE_RANGE;
	y *= y;
	return (x - y) / CURVE_QUARTER;
}

int inverse_quadratic_depth(u_char velocity, u_char center)
{
	int x = (velocity - 1) * CURVE_HALF / CURVE_RANGE;
	int y;
	x = CURVE_UNIT - x * x / CURVE_QUARTER;
	y = (center - 1) * CURVE_HALF / CURVE_RANGE;
	y = CURVE_UNIT - y * y / CURVE_QUARTER;
	return x - y;
}

int concave_depth(u_char velocity, u_char center)
{
	int x = CURVE_UNIT - (velocity - 1) * CURVE_HALF / CURVE_RANGE;
	int y;
	x = CURVE_UNIT - x * x / CURVE_QUARTER;
	y = CURVE_UNIT - (center - 1) * CURVE_HALF / CURVE_RANGE;
	y = CURVE_UNIT - y * y / CURVE_QUARTER;
	return x - y;
}

int inverse_concave_depth(u_char velocity, u_char center)
{
	int x = CURVE_UNIT - (velocity - 1) * CURVE_HALF / CURVE_RANGE;
	int y;

	x = x * x / CURVE_QUARTER;
	y = CURVE_UNIT - (center - 1) * CURVE_HALF / CURVE_RANGE;
	y = y * y / CURVE_QUARTER;
	return x - y;
}

int centered_linear(u_char velocity, u_char center)
{
	int range;

	if (velocity == center)
		return 0;
	range = velocity > center ? MIDI_DATA_MAX - center : center - 1;
	return (velocity - center) * CURVE_UNIT / range;
}

int centered_reverse(u_char velocity, u_char center)
{
	int range;

	if (velocity == center)
		return 0;
	range = velocity > center ? MIDI_DATA_MAX - center : center - 1;
	return (center - velocity) * CURVE_UNIT / range;
}

int centered_quadratic(u_char velocity, u_char center)
{
	int x;

	if (velocity == center)
		return 0;
	x = (velocity - center) * CURVE_HALF;
	if (velocity > center) {
		x = x / (MIDI_DATA_MAX - center);
		return x * x / CURVE_QUARTER;
	}
	x = x / (center - 1);
	return -(x * x / CURVE_QUARTER);
}

int centered_concave(u_char velocity, u_char center)
{
	int x;

	if (velocity == center)
		return 0;
	x = (velocity - center) * CURVE_HALF;
	if (velocity > center) {
		x = CURVE_HALF - x / (MIDI_DATA_MAX - center);
		return CURVE_UNIT - x * x / CURVE_QUARTER;
	}
	x = CURVE_HALF + x / (center - 1);
	return x * x / CURVE_QUARTER - CURVE_UNIT;
}

static int (*depth_curves[])(u_char, u_char) = { linear_depth, reverse_depth, quadratic_depth, inverse_quadratic_depth,
	concave_depth, inverse_concave_depth, centered_linear, centered_reverse, centered_quadratic, centered_concave };

int velocity_curve(u_char velocity, u_char center, u_char curve, const sceHSynUserVelocityMap *table, int count)
{
	int index = curve >> 4;
	u_char shape;

	index--;
	if (index != -1 && index < count) {
		table += index;
		velocity =
		    table->velMap[velocity - sceHSynMinVelocity]; /* NOTE: bug: velocity 127 indexes past the map. */
		center = table->velMap[center - sceHSynMinVelocity];
	}
	shape = curve & CURVE_MASK;
	if (shape > CURVE_COUNT) /* NOTE: bug: shape 10 indexes past the table. */
		shape = 0;
	return depth_curves[shape](velocity, center);
}

u_char linear_gain(u_char value)
{
	return value;
}

u_char reverse_gain(u_char value)
{
	return MIDI_UNITY - value;
}

u_char quadratic_gain(u_char value)
{
	u_int gain = value;

	gain = gain * gain / MIDI_DATA_MAX;
	return gain ? gain : 1;
}

u_char inverse_quadratic_gain(u_char value)
{
	return MIDI_UNITY - quadratic_gain(value);
}

u_char concave_gain(u_char value)
{
	return MIDI_UNITY - quadratic_gain(MIDI_UNITY - value);
}

u_char inverse_concave_gain(u_char value)
{
	return quadratic_gain(MIDI_UNITY - value);
}

static u_char (*gain_curves[])(u_char) = { linear_gain, reverse_gain, quadratic_gain, inverse_quadratic_gain,
	concave_gain, inverse_concave_gain, linear_gain, reverse_gain, quadratic_gain, inverse_quadratic_gain };

u_char apply_velocity_curve(u_char velocity, u_char curve, const sceHSynUserVelocityMap *table, int count)
{
	int index = curve >> 4;
	u_char shape;

	index--;
	if (index != -1 && index < count) {
		table += index;
		velocity =
		    table->velMap[velocity - sceHSynMinVelocity]; /* NOTE: bug: velocity 127 indexes past the map. */
	}
	shape = curve & CURVE_MASK;
	if (shape > CURVE_COUNT) /* NOTE: bug: shape 10 indexes past the table. */
		shape = 0;
	return gain_curves[shape](velocity);
}
