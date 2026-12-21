#ifndef AUTHKEY_H
#define AUTHKEY_H

/*
 * The key image handed to the IOP: a random generator and the layers of
 * encryption around the console IDs and the Sys1 record.
 */

#include <eetypes.h>
#include <auth_image.h>

void rnd_srand(u_int seed);
int rnd_rand(void);
int rnd_init(void);
int rnd_word(u_int *p);
int rnd_word4(u_int *p);
int rnd_blocks(u_int *out, u_int size, u_int base);

/* a random byte, from the top bits of the generator */
#define RAND_BYTE()     ((u_char)(rnd_rand() / 2147483648.0f * 256.0f))

#include <rand_fill.h>

#define ILINK_ID_SIZE   8

int rec2_make(u_char *out, u_int size, u_int *outlen, u_char *in, u_int len, u_char *kin, u_char *blk, u_char *bkey,
    u_char *kkey, u_char flag);

int key_image_build(u_char *buf, u_int bufsize, u_int size, u_char *hdr, u_int hdrlen, u_char *sys1key, u_char *guid,
    u_char *model, u_char *ilink, u_char *clock);

#endif /* AUTHKEY_H */
