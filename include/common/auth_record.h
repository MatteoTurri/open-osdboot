#ifndef AUTH_RECORD_H
#define AUTH_RECORD_H

#include <des_blocks.h>

/* the layout of a key set */
#define KEYSET_KEY2     8
#define KEYSET_KEY3     16
#define KEYSET_IV       24
#define KEYSET_SIZE     32
#define KEYSET_NBLOCKS  (KEYSET_SIZE / DES_BLOCK_SIZE)
/* size of a key record, and of the blocks of the image */
#define REC_SIZE        0x80
/* the entries of the table of block numbers, one DES block each */
#define KEY_NBLOCKS     32
/* the data of a record follows three DES blocks: the flag's, the encrypted clock and a random one */
#define REC_DATA        (3 * DES_BLOCK_SIZE)

/* the key of the table entries, and the keys of the two entries BBSYS103 uses */
#define AUTH_WORD_KEK { \
    0xea, 0xf9, 0x23, 0x67, 0x41, 0xdc, 0x06, 0xc5, \
}

#define AUTH_WORD_KEY03 { \
    0x5a, 0x52, 0x46, 0xe0, 0x33, 0x18, 0xf8, 0xd8, \
    0x87, 0x66, 0xe0, 0x39, 0xe3, 0x3f, 0xdf, 0x7b, \
    0x11, 0x65, 0x46, 0x5d, 0xe4, 0xf5, 0x85, 0xef, \
    0x16, 0x80, 0x61, 0x57, 0xb2, 0x8d, 0xc8, 0x0c, \
}

#define AUTH_WORD_KEY04 { \
    0xe0, 0x0f, 0xed, 0x14, 0x27, 0xe6, 0xed, 0xaf, \
    0x4c, 0xcd, 0xe8, 0x30, 0x0d, 0xc8, 0xac, 0x1f, \
    0x2e, 0xf2, 0x7c, 0x12, 0xe8, 0x02, 0x01, 0xfe, \
    0x83, 0x63, 0x55, 0x35, 0xf1, 0x1e, 0x42, 0xd1, \
}

int rec_make(u_char *out, u_int size, u_int *outlen, u_char *in, u_int len, u_char *kin, u_char *blk, u_char *bkey,
    u_char *kkey, u_char flag);
int rec_wrap(u_char *out, u_int size, u_int *outlen, u_char *in, u_int len, u_char *kin, u_char *kkey);

#endif /* AUTH_RECORD_H */
