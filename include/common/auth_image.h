#ifndef AUTH_IMAGE_H
#define AUTH_IMAGE_H

/*
 * The authentication image: the block of IOP memory BBSYS102 reserves, which the
 * EE fills and BBSYS103 adds its records to. It starts with a fixed, encrypted
 * header.
 */
#define AUTH_IMAGE_SIZE     0x4000
#define AUTH_HEAD_SIZE      0x100

/*
 * Where in IOP memory BBSYS102 leaves the address of the image: a random word,
 * then the address XORed with it, the block encrypted under the first half of
 * AUTH_OFFSET_KEY encrypted with its second half.
 */
#define AUTH_OFFSET_ADDR    0x3c8
#define AUTH_OFFSET_KEY     { \
        0x56, 0x66, 0xac, 0x21, 0x4e, 0xef, 0x1d, 0xca, \
        0x94, 0xb7, 0x38, 0x69, 0xc7, 0xd0, 0x5f, 0xd7, \
    }

int key_header_make(u_char *buf, u_int size, u_int len);

#endif /* AUTH_IMAGE_H */
