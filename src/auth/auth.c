/*
 * Boot authentication, from the CD/DVD and Sys1 requests to installation
 * of the image in IOP memory.
 */

#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include <sys1.h>
#include "sce/libcdvd/libcdvd_internal.h"   /* the S command client of libcdvd */
#include "auth.h"
#include "authkey.h"
#include "des.h"
#include "boot/cpu.h"

/* the largest image the builder accepts */
#define AUTH_IMAGE_MAX      0x40000

#define CD_ID_REPLY_SIZE    0x10    /* bytes received by each ID request */

/* Reads the i.LINK ID of the console. */
int sceCdRI(u_char *buffer, u_int *stat)
{
	int ret;

	if (_sceCd_scmd_prechk(4) == 0) { /* diagnostic number differs from CD_SCMD_RI */
		return 0;
	}
	if (sceSifCallRpc(&_sceCd_cd_scmd, CD_SCMD_RI, 0, 0, 0, &_sceCd_scmdrdata, CD_ID_REPLY_SIZE, 0, 0) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	memcpy(buffer, UNCACHED(_sceCd_scmdrdata.scmd.data), ILINK_ID_SIZE);
	*stat = *(u_int *)UNCACHED(&_sceCd_scmdrdata.scmd.stat);
	ret = *(int *)UNCACHED(&_sceCd_scmdrdata.scmd.result);
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

int sceCdReadGUID(u_long *guid)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SCMD_READ_GUID) == 0) {
		return 0;
	}
	if (sceSifCallRpc(&_sceCd_cd_scmd, CD_SCMD_READ_GUID, 0, 0, 0, &_sceCd_scmdrdata, CD_ID_REPLY_SIZE, 0, 0) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	memcpy(guid, UNCACHED(_sceCd_scmdrdata.machine.id), sizeof(_sceCd_scmdrdata.machine.id));
	ret = *(int *)UNCACHED(&_sceCd_scmdrdata.machine.result);
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

int sceCdReadModelID(u_long *id)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SCMD_READ_MODELID) == 0) {
		return 0;
	}
	if (sceSifCallRpc(&_sceCd_cd_scmd, CD_SCMD_READ_MODELID, 0, 0, 0, &_sceCd_scmdrdata, CD_ID_REPLY_SIZE, 0, 0)
	    < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	memcpy(id, UNCACHED(_sceCd_scmdrdata.machine.id), sizeof(_sceCd_scmdrdata.machine.id));
	ret = *(int *)UNCACHED(&_sceCd_scmdrdata.machine.result);
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

#define SYS1_BIND_TRIES 1000
#define SYS1_BIND_DELAY 0x10000

int sys1_bound = 0;
static u_int sys1_buf[SYS1_BUF_WORDS] __attribute__((aligned(EE_CACHE_LINE_SIZE)));
static sceSifClientData sys1_client;

int sys1_bind(void)
{
	int i;
	int retry;

	retry = 0;
	if (!sys1_bound) {
		while (1) {
			sceSifClientData *cd = &sys1_client;

			if (sceSifBindRpc(cd, SYS1_SERVER, 0) < 0) {
				if (++retry > SYS1_BIND_TRIES) {
					return -1;
				}
			}
			if (cd->serve != 0) {
				break;
			}
			i = SYS1_BIND_DELAY;
			while (i--)
				;
		}
		sys1_bound = 1;
	}
	return 0;
}

/* Reads a 32-byte record from the Sys1 driver; the reply buffer is cleared afterwards. */
int sys1_get_key(struct sys1_key *key)
{
	int i;

	sys1_buf[0] = 0;
	if (sceSifCallRpc(&sys1_client, SYS1_FN_GET, 0, sys1_buf, SYS1_SEND_SIZE, sys1_buf, SYS1_RECV_SIZE, 0, 0) < 0
	    || sys1_buf[0] != 0) {
		goto fail;
	}
	*key = *(struct sys1_key *)&sys1_buf[1];
	if (sceSifCallRpc(&sys1_client, SYS1_FN_END, 0, sys1_buf, SYS1_SEND_SIZE, sys1_buf, SYS1_RECV_SIZE, 0, 0) < 0) {
		goto fail;
	}
	for (i = SYS1_BUF_WORDS - 1; i >= 0; i--) {
		sys1_buf[i] = 0;
	}
	return sizeof(struct sys1_key);

fail:
	sceSifCallRpc(&sys1_client, SYS1_FN_END, 0, sys1_buf, SYS1_SEND_SIZE, sys1_buf, SYS1_RECV_SIZE, 0, 0);
	for (i = SYS1_BUF_WORDS - 1; i >= 0; i--) {
		sys1_buf[i] = 0;
	}
	return -1;
}

/* Builds the image in the first len bytes of buf. Overwrites the temporary
   buffers on both success and failure. */
int auth_image_build(u_char *buf, u_int size, u_int len)
{
	struct sys1_key key;
	u_char guid[8];
	u_char model[4];    /* NOTE: bug: sceCdReadModelID writes 8 bytes */
	sceCdCLOCK clock;
	u_char hdr[AUTH_HEAD_SIZE];
	u_char ilink[ILINK_ID_SIZE];
	u_int stat;

	if (len > AUTH_IMAGE_MAX || size < len) {
		goto fail;
	}
	if (sceCdReadClock(&clock) != 1) {
		goto fail;
	}
	if (key_header_make(hdr, sizeof(hdr), sizeof(hdr)) < 0) {
		goto fail;
	}
	if (sys1_bind() < 0) {
		goto fail;
	}
	if (sceCdReadGUID((u_long *)guid) == 0) {
		goto fail;
	}
	if (sceCdReadModelID((u_long *)model) == 0) {
		goto fail;
	}
	if (sceCdRI(ilink, &stat) != 1 || stat != 0) {
		goto fail;
	}
	memset(&key, 0, sizeof(key)); /* the Sys1 key needs a Sony disk: none */
	if (key_image_build(buf, size, len, hdr, sizeof(hdr), key.data, guid, model, ilink, (u_char *)&clock) < 0) {
		goto fail;
	}
	RAND_FILL(&key, sizeof(key));
	RAND_FILL(guid, sizeof(guid));
	RAND_FILL(model, sizeof(model));
	RAND_FILL(&clock, DES_BLOCK_SIZE);
	RAND_FILL(hdr, sizeof(hdr));
	RAND_FILL(ilink, sizeof(ilink));
	return 0;

fail:
	RAND_FILL(&key, sizeof(key));
	RAND_FILL(guid, sizeof(guid));
	RAND_FILL(model, sizeof(model));
	RAND_FILL(&clock, DES_BLOCK_SIZE);
	RAND_FILL(hdr, sizeof(hdr));
	RAND_FILL(ilink, sizeof(ilink));
	return -1;
}

/* IOP memory, uncached; the offset of the image there is kept encrypted */
#define IOP_RAM_UNCACHED ((u_char *)0xbc000000)

/* Installs the image body only if its header equals the one in IOP memory. */
int auth_image_install(u_char *buf, u_int size)
{
	u_char key[DES_BLOCK_SIZE + DES_KEY_SIZE] = AUTH_OFFSET_KEY;
	u_char k[DES_KEY_SIZE];
	u_char v[DES_BLOCK_SIZE];
	u_char *iop = IOP_RAM_UNCACHED;
	u_char *p;
	u_int off;
	int status;

	if (size > AUTH_IMAGE_MAX) {
		return -1;
	}
	status = cpu_get_status();
	cpu_set_status(status & ~SR_KERNEL_DI);
	if (des_ecb_enc(key, key + DES_KEY_SIZE, k, 1) < 0) {
		goto fail;
	}
	if (des_ecb_dec(iop + AUTH_OFFSET_ADDR, k, v, 1) < 0) {
		goto fail;
	}
	off = ((u_int *)v)[0] ^ ((u_int *)v)[1];
	RAND_FILL(key, DES_BLOCK_SIZE + DES_KEY_SIZE);
	RAND_FILL(k, DES_KEY_SIZE);
	RAND_FILL(v, DES_BLOCK_SIZE);
	p = iop + off;
	if (memcmp(p, buf, AUTH_HEAD_SIZE) != 0) {
		goto fail;
	}
	RAND_FILL(p, AUTH_HEAD_SIZE);
	memcpy(p + AUTH_HEAD_SIZE, buf + AUTH_HEAD_SIZE, size - AUTH_HEAD_SIZE);
	cpu_set_status(status);
	return 0;

fail:
	cpu_set_status(status);
	return -1;
}
