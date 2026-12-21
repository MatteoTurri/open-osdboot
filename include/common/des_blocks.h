#ifndef DES_BLOCKS_H
#define DES_BLOCKS_H

/*
 * DES and two-key or three-key triple DES on byte buffers. Keys and blocks
 * are 8 bytes each. n counts blocks. Every routine returns 0, or -1 on an error.
 */

#define DES_BLOCK_SIZE  8
#define DES_KEY_SIZE    8

int des_ecb_enc(u_char *in, u_char *key, u_char *out, u_int n);
int des_ecb_dec(u_char *in, u_char *key, u_char *out, u_int n);
int des_cbc_enc(u_char *in, u_char *key, u_char *out, u_char *iv, u_int n);
int des_cbc_dec(u_char *in, u_char *key, u_char *out, u_char *iv, u_int n);
int des3_ecb_enc(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_int n);
int des3_ecb_dec(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_int n);
int des2_ecb_enc(u_char *in, u_char *key1, u_char *key2, u_char *out, u_int n);
int des2_ecb_dec(u_char *in, u_char *key1, u_char *key2, u_char *out, u_int n);
int des3_cbc_enc(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_char *iv, u_int n);
int des3_cbc_dec(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_char *iv, u_int n);
int des2_cbc_enc(u_char *in, u_char *key1, u_char *key2, u_char *out, u_char *iv, u_int n);
int des2_cbc_dec(u_char *in, u_char *key1, u_char *key2, u_char *out, u_char *iv, u_int n);
int des_cbc_dec_inplace(u_char *in, u_char *key, u_char *out, u_char *iv, u_int n);
int des3_cbc_dec_inplace(u_char *in, u_char *key1, u_char *key2, u_char *key3, u_char *out, u_char *iv, u_int n);
int des2_cbc_dec_inplace(u_char *in, u_char *key1, u_char *key2, u_char *out, u_char *iv, u_int n);

#endif /* DES_BLOCKS_H */
