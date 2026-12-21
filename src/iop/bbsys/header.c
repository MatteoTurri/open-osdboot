/* The fixed, encrypted header of the authentication image. */

#include <types.h>
#include <sysclib.h>
#include <des_blocks.h>
#include <auth_image.h>

/* Clears a buffer, puts a fixed header at its start and encrypts its first len bytes
   with a fixed key. */
int key_header_make(u_char *buf, u_int size, u_int len)
{
	u_char magic[] = {
		0x4d,
		0x05,
		0xbb,
		0x56,
		0x23,
		0x3b,
		0xfe,
		0x66,
	};
	u_char key[] = {
		0xec,
		0x34,
		0x37,
		0xd6,
		0x6e,
		0xf7,
		0x54,
		0x42,
		0x43,
		0x9d,
		0x10,
		0xba,
		0x70,
		0xbf,
		0x60,
		0xbd,
	};

	if (size < len || (len % DES_BLOCK_SIZE) != 0 || len < DES_BLOCK_SIZE) {
		goto error;
	}
	memset(buf, 0, size);
	memcpy(buf, magic, sizeof(magic));
	if (des_cbc_enc(buf, key, buf, key + DES_KEY_SIZE, len / DES_BLOCK_SIZE) < 0) {
		goto error;
	}
	return 0;

error:
	return -1;
}
