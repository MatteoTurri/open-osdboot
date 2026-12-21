/* modhsyn: Signed samples from the high half of the random sequence. */

#include "hsyn.h"

static u_int seed = 47114711;

short random_sample(void)
{
	seed = seed * 1103515245 + 12345;
	return (int)seed >> 16;
}
