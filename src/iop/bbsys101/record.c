/* Build the Sys1 record from the drive's SCE identification sector. */

#include <types.h>
#include <sysclib.h>
#include <des_blocks.h>
#include <sys1.h>
#include "record.h"

#define ID_FIELD1_OFFSET    0x40
#define ID_FIELD2_OFFSET    0x50

static u_char sys1_kek[DES_KEY_SIZE] = SYS1_RECORD_KEY;

void sys1_make_record(u_char *record, const u_char *id)
{
	memcpy(record, id + ID_FIELD1_OFFSET, DES_BLOCK_SIZE);
	memcpy(record + DES_BLOCK_SIZE, id + ID_FIELD2_OFFSET, 2 * DES_BLOCK_SIZE);
	memset(record + 3 * DES_BLOCK_SIZE, 0, DES_BLOCK_SIZE);
	des_ecb_enc(record, sys1_kek, record, sizeof(struct sys1_key) / DES_BLOCK_SIZE);
}
