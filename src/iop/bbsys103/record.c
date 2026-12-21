/* The records BBSYS103 adds to the authentication image. */

#include <types.h>
#include <auth_record.h>
#include "../bbsys/random.h"

/* copies n bytes */
#define COPY_BYTES(dst, src, n) \
    { \
        int i_; \
        u_char *d_ = (u_char *)(dst); \
        u_char *s_ = (u_char *)(src); \
        for (i_ = 0; i_ < (n); i_++) \
            d_[i_] = s_[i_]; \
    }

/* Encrypts the block in into out with the triple DES key set key. */
int rec_enc_block(u_char *out, u_char *in, u_char *key)
{
	return des3_cbc_enc(in, key, key + KEYSET_KEY2, key + KEYSET_KEY3, out, key + KEYSET_IV, 1);
}

/* The first block carries the flag; the next two, encrypted with the data,
 * are a random block and blk encrypted with bkey. The data is then encrypted
 * again with double DES, keyed by the first three blocks.
 */
int rec_make(u_char *out, u_int size, u_int *outlen, u_char *in, u_int len, u_char *kin, u_char *blk, u_char *bkey,
    u_char *kkey, u_char flag)
{
	int ret = -1; /* redundant as written */
	u_char tmp[size];
	u_char *p;
	u_int n;
	u_char k[KEYSET_SIZE];

	n = (len + DES_BLOCK_SIZE - 1) / DES_BLOCK_SIZE * DES_BLOCK_SIZE;
	*outlen = n + REC_DATA;
	if (size < *outlen) {
		*outlen = 0;
		ret = -1;
		goto out;
	}
	p = tmp;
	RAND_FILL(p, DES_BLOCK_SIZE);
	p[0] = (p[0] << 2) + flag;
	p += DES_BLOCK_SIZE;
	COPY_BYTES(p, in, len);
	p += len;
	/* Pad to a full block by repeating the start of the input. */
	COPY_BYTES(p, in, n - len);
	p += n - len;
	RAND_FILL(p, DES_BLOCK_SIZE);
	p += DES_BLOCK_SIZE;
	if (rec_enc_block(p, blk, bkey) < 0) {
		ret = -1;
		goto out;
	}
	if (des_ecb_enc(kin, kkey, k, KEYSET_NBLOCKS) < 0) {
		ret = -1;
		goto out;
	}
	if (des3_cbc_enc(tmp + DES_BLOCK_SIZE, k, k + KEYSET_KEY2, k + KEYSET_KEY3, tmp + DES_BLOCK_SIZE, k + KEYSET_IV,
	        (*outlen - DES_BLOCK_SIZE) / DES_BLOCK_SIZE)
	    < 0) {
		ret = -1;
		goto out;
	}
	COPY_BYTES(out, tmp, DES_BLOCK_SIZE);
	COPY_BYTES(out + DES_BLOCK_SIZE, tmp + (n + DES_BLOCK_SIZE), 2U * DES_BLOCK_SIZE);
	COPY_BYTES(out + REC_DATA, tmp + DES_BLOCK_SIZE, n);
	if (des2_cbc_enc(out + REC_DATA, out, out + DES_BLOCK_SIZE, out + REC_DATA, out + 2 * DES_BLOCK_SIZE,
	        (*outlen - REC_DATA) / DES_BLOCK_SIZE)
	    < 0) {
		ret = -1;
		goto out;
	}
	ret = 0;

out:
	RAND_FILL(tmp, size);
	RAND_FILL(k, KEYSET_SIZE);
	return ret;
}

/* The wrapped record starts with the random key set that encrypts it, stored
 * IV first and the keys in reverse order, itself encrypted under the key set
 * made by encrypting kin with kkey.
 */
int rec_wrap(u_char *out, u_int size, u_int *outlen, u_char *in, u_int len, u_char *kin, u_char *kkey)
{
	int ret = -1; /* redundant as written */
	u_char k[KEYSET_SIZE];

	if (len % DES_BLOCK_SIZE != 0) {
		ret = -1;
		goto out;
	}
	if (size < len + KEYSET_SIZE) {
		ret = -1;
		goto out;
	}
	RAND_FILL(out, KEYSET_SIZE);
	if (des3_cbc_enc(in, out + KEYSET_IV, out + KEYSET_KEY3, out + KEYSET_KEY2, out + KEYSET_SIZE, out,
	        len / DES_BLOCK_SIZE)
	    < 0) {
		ret = -1;
		goto out;
	}
	if (des_ecb_enc(kin, kkey, k, KEYSET_NBLOCKS) < 0) {
		ret = -1;
		goto out;
	}
	if (des3_cbc_enc(out, k, k + KEYSET_KEY2, k + KEYSET_KEY3, out, k + KEYSET_IV, KEYSET_NBLOCKS) < 0) {
		ret = -1;
		goto out;
	}
	*outlen = len + KEYSET_SIZE;
	ret = 0;

out:
	RAND_FILL(k, KEYSET_SIZE);
	return ret;
}
