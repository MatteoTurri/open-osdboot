/* Random bytes and words for the authentication image. */

#ifndef BBSYS_RANDOM_H
#define BBSYS_RANDOM_H

#include <types.h>

void rnd_srand(u_int seed);
u_int rnd_rand(void);
u_int rnd_init(void);
int rnd_word(u_int *p);
int rnd_word4(u_int *p);

/* Take the top eight bits of the 31-bit result. */
#define RAND_BYTE() ((u_char)(rnd_rand() * 256ULL / 0x80000000ULL))
#include <rand_fill.h>

#endif /* BBSYS_RANDOM_H */
