/* The command byte and the two disc records in the EE's authentication image. */

#include <sysclib.h>
#include "image.h"
#include "../bbsys/random.h"

#define DISC_SLOT       4
#define TITLE_SLOT      5
#define RECORD_FLAG     2
#define RECORD_BASE     (REC_SIZE + KEY_NBLOCKS * DES_BLOCK_SIZE)

/* clang-format off */
static u_char clock_keys[KEYSET_SIZE] = {
	0x05, 0x06, 0x52, 0x98, 0x18, 0xea, 0x00, 0x1c,
	0xe3, 0xce, 0x44, 0x3a, 0xfc, 0x5e, 0xa5, 0x3e,
	0xcd, 0x3b, 0x07, 0x6d, 0x23, 0x4f, 0xa5, 0x15,
	0x66, 0x38, 0x0d, 0x5b, 0xb7, 0x2b, 0xa4, 0xbd,
};
/* clang-format on */

static u_char record_kek[DES_KEY_SIZE] = {
	0xca,
	0x0b,
	0x01,
	0xdf,
	0x0b,
	0x61,
	0xda,
	0x4d,
};

/* clang-format off */
static u_char disc_keys[KEYSET_SIZE] = {
	0x97, 0xae, 0xed, 0xe6, 0xac, 0x18, 0x43, 0xa7,
	0xce, 0x2e, 0xa1, 0x9a, 0xcc, 0x04, 0x59, 0x9c,
	0x7e, 0x1f, 0xa4, 0xa1, 0xeb, 0x34, 0xc0, 0x8c,
	0xf4, 0x5d, 0x65, 0xa1, 0xa4, 0xdd, 0xa8, 0x3b,
};

static u_char title_keys[KEYSET_SIZE] = {
	0xe3, 0x2f, 0x80, 0xa0, 0xff, 0xa4, 0x35, 0xf3,
	0x32, 0x6a, 0xb5, 0x6d, 0x8e, 0xa1, 0xb1, 0x58,
	0x77, 0x56, 0xdb, 0xa5, 0x30, 0x79, 0x5a, 0x77,
	0x0a, 0x41, 0x3f, 0xf5, 0x84, 0xa5, 0x24, 0x68,
};

static u_char wrap_keys[KEYSET_SIZE] = {
	0x20, 0x4c, 0x6d, 0xf1, 0x44, 0xdd, 0x02, 0x94,
	0xaa, 0xfd, 0xfe, 0x6a, 0xd1, 0x9f, 0x16, 0x57,
	0x53, 0x99, 0xaa, 0xa2, 0x55, 0xa4, 0xbb, 0x37,
	0x24, 0xf3, 0xbc, 0x2b, 0x23, 0xc4, 0x18, 0x44,
};
/* clang-format on */

static u_char wrap_kek[DES_KEY_SIZE] = {
	0xcd,
	0x6b,
	0x3d,
	0x69,
	0x8f,
	0x86,
	0x2b,
	0xc9,
};

static u_char word_kek[DES_KEY_SIZE] = AUTH_WORD_KEK;

static u_char word_key03[KEYSET_SIZE] = AUTH_WORD_KEY03;

static u_char word_key04[KEYSET_SIZE] = AUTH_WORD_KEY04;

static void read_block_number(u_int *number, u_char *data)
{
	*number = ((u_int)data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
}

int image_command(volatile u_char **command, u_char *image, u_int header, u_int size)
{
	*command = image + header + (REC_SIZE - 1);
	if (*command > image + size) /* NOTE: bug: the one-past-end address is accepted. */
		goto fail;
	return 0;

fail:
	return -1;
}

/* The index in the encrypted table is one-based. */
static int record_slot(u_char **slot, u_char *image, u_int header, u_int size, u_int index, u_char *word_key)
{
	u_char *entry;
	u_char block[DES_BLOCK_SIZE];
	u_int number;
	u_char key[KEYSET_SIZE];

	entry = image + header + (REC_SIZE + (index - 1) * DES_BLOCK_SIZE);
	des_ecb_dec(word_key, word_kek, key, KEYSET_NBLOCKS);
	des3_cbc_dec_inplace(entry, key, key + KEYSET_KEY2, key + KEYSET_KEY3, block, key + KEYSET_IV, 1);
	read_block_number(&number, block);
	*slot = image + header + (RECORD_BASE + number * REC_SIZE);
	if (*slot + DES_BLOCK_SIZE > image + size) /* NOTE: bug: only the first DES block of the record is checked. */
		goto fail;
	RAND_FILL(block, DES_BLOCK_SIZE);
	RAND_FILL(key, KEYSET_SIZE);
	return 0;

fail:
	RAND_FILL(block, DES_BLOCK_SIZE);
	RAND_FILL(key, KEYSET_SIZE);
	return -1;
}

int disc_record_slot(u_char **slot, u_char *image, u_int header, u_int size)
{
	if (record_slot(slot, image, header, size, DISC_SLOT, word_key03) < 0)
		goto fail;
	return 0;

fail:
	return -1;
}

int title_record_slot(u_char **slot, u_char *image, u_int header, u_int size)
{
	if (record_slot(slot, image, header, size, TITLE_SLOT, word_key04) < 0)
		goto fail;
	return 0;

fail:
	return -1;
}

static int make_record(u_char *out, u_char *data, u_int len, u_char *keys, u_char flag, u_char *clock)
{
	u_char record[REC_SIZE];
	u_int record_len;
	u_char wrapped[REC_SIZE];
	u_int wrapped_len;

	if (rec_make(record, REC_SIZE, &record_len, data, len, keys, clock, clock_keys, record_kek, flag) < 0)
		goto fail;
	if (rec_wrap(wrapped, REC_SIZE, &wrapped_len, record, record_len, wrap_keys, wrap_kek) < 0)
		goto fail;
	RAND_FILL(out, REC_SIZE);
	memcpy(out, wrapped, wrapped_len);
	RAND_FILL(record, REC_SIZE);
	RAND_FILL(wrapped, REC_SIZE);
	return 0;

fail:
	RAND_FILL(record, REC_SIZE);
	RAND_FILL(wrapped, REC_SIZE);
	return -1;
}

/* Split the fourth byte into two nibbles, then take the first three in reverse order. */
int make_disc_record(u_char *out, u_char *id, u_char *clock)
{
	u_char digits[DISC_ID_SIZE];

	digits[0] = (id[3] >> 4) & 0xf;
	digits[1] = id[3] & 0xf;
	digits[2] = id[2];
	digits[3] = id[1];
	digits[4] = id[0];
	if (make_record(out, digits, DISC_ID_SIZE, disc_keys, RECORD_FLAG, clock) < 0)
		goto fail;
	RAND_FILL(digits, DISC_ID_SIZE);
	return 0;

fail:
	RAND_FILL(digits, DISC_ID_SIZE);
	return -1;
}

int make_title_record(u_char *out, u_char *title, u_char *clock)
{
	if (make_record(out, title, TITLE_ID_SIZE, title_keys, RECORD_FLAG, clock) < 0)
		goto fail;
	return 0;

fail:
	return -1;
}
