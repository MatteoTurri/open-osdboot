#ifndef LIBDES_H
#define LIBDES_H

/*
 * libdes: the steps of DES on 64-bit words, its key schedule, and base64.
 */

#include <eetypes.h>

#define DES_ROUNDS      16

u_long des_ip(u_long block);
u_long des_fp(u_long block);
u_long des_expand(u_long r);
u_long des_perm(u_long x);
u_long des_sbox(u_long x);
/* stores the DES_ROUNDS subkeys of key at ks */
void des_setkey(u_long *ks, u_long key);
int base64_encode(char *dst, const u_char *src, int len);

#endif /* LIBDES_H */
