/* The random generator shared by BBSYS102 and BBSYS103. */

#include <cdvdman.h>
#include <thbase.h>
#include "random.h"

#define RND_MULT    1103515245
#define RND_ADD     123456789

static u_int next = 1;

void rnd_srand(u_int seed)
{
	next = seed;
}

/* Swap the halves of the new state and drop the sign bit. */
u_int rnd_rand(void)
{
	u_int high, low;

	next = next * RND_MULT + RND_ADD;
	high = (next << 16) & 0xffff0000;
	low = (next >> 16) & 0xffff;
	return (high | low) & 0x7fffffff;
}

/* Seeds the generator from the drive's clock and the system time. */
u_int rnd_init(void)
{
	sceCdCLOCK rtc;
	union {
		u_char c[4];
		u_int i;
	} seed;
	SysClock clock;

	sceCdReadClock(&rtc);
	seed.c[0] = rtc.day;
	seed.c[1] = rtc.hour;
	seed.c[2] = rtc.minute;
	seed.c[3] = rtc.second;
	GetSystemTime(&clock);
	seed.i = seed.i + clock.hi + clock.low;
	rnd_srand(seed.i);
	return 0;
}

/* Stores at p a random word, made one random byte at a time from the top. */
int rnd_word(u_int *p)
{
	u_char c;

	c = 0; /* redundant as written */
	c = RAND_BYTE();
	*p = (u_int)c << 24;
	c = RAND_BYTE();
	*p |= c << 16;
	c = RAND_BYTE();
	*p |= c << 8;
	c = RAND_BYTE();
	*p |= c;
	return 0;
}

/* Stores four random words at p. */
int rnd_word4(u_int *p)
{
	rnd_word(p);
	rnd_word(p + 1);
	rnd_word(p + 2);
	rnd_word(p + 3);
	return 0;
}
