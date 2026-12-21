/*
 * Encrypted packages: header decoding, checksums and decryption.
 */

#include <stdlib.h>
#include <string.h>
#include "encpack.h"

u_int encpack_key[4] = { 0xe79917fe, 0x66048f91, 0xe4e01a2d, 0x73ab8070 };
u_int encpack_delta = 0x9e3779b9;

/* Copies a string into the package's string pool. */
char *encpack_strdup(struct encpack *pack, char *s)
{
	int len;
	char *p;

	len = strlen(s);
	if (pack->pool_cur + len >= pack->pool_base + pack->pool_size) {
		return NULL;
	}
	memcpy(pack->pool_cur, s, len);
	p = pack->pool_cur;
	pack->pool_cur += len;
	*pack->pool_cur++ = '\0';
	return p;
}

/* the room for the strings of the headers, after the struct */
#define ENCPACK_POOL_SIZE   0x1000

/* Returns NULL on allocation failure. Otherwise check pack->error. */
struct encpack *encpack_create(const char *name, void *buf, int size, int (*log)(const char *fmt, ...))
{
	struct encpack *pack;
	XDR xdrs;
	struct encpack_cksum cksum;

	pack = malloc(sizeof(*pack) + ENCPACK_POOL_SIZE);
	if (pack == NULL) {
		if (log != NULL) {
			log("malloc failed\n");
		}
		return NULL;
	}
	memset(pack, 0, sizeof(*pack));
	pack->log = log;
	pack->error = 0; /* redundant as written */
	pack->pool_cur = pack->pool_base = (char *)(pack + 1);
	pack->pool_size = ENCPACK_POOL_SIZE;

	xdrmem_create(&xdrs, buf, size, XDR_DECODE);
	if (!xdr_encpack_header(&xdrs, &pack->header)) {
		if (pack->log != NULL) {
			pack->log("encpack_header decode error\n");
		}
		pack->error = ENCPACK_ERR_DECODE;
		return pack;
	}
	pack->flags |= ENCPACK_HAVE_HEADER;
	if (!xdr_encpack_exheader(&xdrs, &pack->exheader)) {
		if (pack->log != NULL) {
			pack->log("encpack_exheader decode error(ignored)\n");
		}
		pack->exheader.version = 0;
	} else {
		pack->flags |= ENCPACK_HAVE_EXHEADER;
	}
	XDR_SETPOS(&xdrs, pack->header.size);
	memset(&cksum, 0, sizeof(cksum));
	if (!xdr_encpack_cksum(&xdrs, &cksum)) {
		if (pack->log != NULL) {
			pack->log("encpack_cksum decode error\n");
		}
		pack->error = ENCPACK_ERR_DECODE;
		return pack;
	}
	XDR_DESTROY(&xdrs);

	if (cksum.headercksum != crc_size(buf, pack->header.size)) {
		if (pack->log != NULL) {
			pack->log("cksum.headercksum = %d\n", cksum.headercksum);
		}
		if (pack->log != NULL) {
			pack->log("crc_size() = %d\n", crc_size(buf, pack->header.size));
		}
		pack->error = ENCPACK_ERR_CKSUM;
		return pack;
	}
	pack->packoffset = pack->header.size + cksum.headersize;
	pack->packsize = pack->header.packsize;
	pack->packcksum = cksum.packcksum;
	pack->name = encpack_strdup(pack, pack->header.name);
	pack->strversion = encpack_strdup(pack, pack->header.strversion);
	pack->majorversion = pack->header.majorversion;
	pack->minorversion = pack->header.minorversion;
	pack->distarea = encpack_strdup(pack, pack->header.distarea);
	pack->timestamp = pack->header.timestamp;
	pack->date = encpack_strdup(pack, pack->header.date);
	pack->time = encpack_strdup(pack, pack->header.time);
	if (pack->exheader.version != ENCPACK_EXHEADER_V1) {
		if (pack->log != NULL) {
			pack->log("unknown exheader version %d\n", pack->exheader.version);
		}
	}
	return pack;
}

void encpack_destroy(struct encpack *pack)
{
	XDR xdrs;

	if (pack->flags & ENCPACK_HAVE_HEADER) {
		xdrmem_create(&xdrs, NULL, 0, XDR_FREE);
		if (!xdr_encpack_header(&xdrs, &pack->header)) {
			if (pack->log != NULL) {
				pack->log("encpack_destroy: free header failed\n");
			}
		}
		XDR_DESTROY(&xdrs);
	}
	if (pack->flags & ENCPACK_HAVE_EXHEADER) {
		xdrmem_create(&xdrs, NULL, 0, XDR_FREE);
		if (!xdr_encpack_exheader(&xdrs, &pack->exheader)) {
			if (pack->log != NULL) {
				pack->log("encpack_destroy: free ex. header failed\n");
			}
		}
		XDR_DESTROY(&xdrs);
	}
	memset(pack, 0, sizeof(*pack));
	free(pack);
}

/* On success, packoffset and packsize describe the data in place. */
int encpack_decrypt(struct encpack *pack, void *buf, int size)
{
	XDR xdrs;
	struct encpack_cksum cksum;

	if (size < pack->packoffset + pack->packsize) {
		if (pack->log != NULL) {
			pack->log("data length is too short\n");
		}
		goto fail;
	}
	if (pack->packcksum != crc_size((u_char *)buf + pack->packoffset, pack->packsize)) {
		if (pack->log != NULL) {
			pack->log("pack->packcksum = %u\n", pack->packcksum);
			if (pack->log != NULL) {
				pack->log("crc_size(size=%d) = %u\n", pack->packsize,
				    crc_size((u_char *)buf + pack->packoffset, pack->packsize));
			}
		}
		goto fail;
	}
	if (pack->log != NULL) {
		pack->log("decrypt &buf[%d], %d words\n", pack->packoffset, pack->packsize / sizeof(u_int));
	}
	btea((u_int *)((u_char *)buf + pack->packoffset), -(pack->packsize / sizeof(u_int)), encpack_key);

	xdrmem_create(&xdrs, (u_char *)buf + pack->packoffset, pack->packsize, XDR_DECODE);
	memset(&cksum, 0, sizeof(cksum));
	if (!xdr_encpack_cksum(&xdrs, &cksum)) {
		if (pack->log != NULL) {
			pack->log("xdr error\n");
		}
		goto fail;
	}
	XDR_DESTROY(&xdrs);
	if (cksum.headersize <= 0 || pack->packoffset + cksum.headersize >= size) {
		if (pack->log != NULL) {
			pack->log("invalid cksum.headersize, %d(0x%x)\n", cksum.headersize, cksum.headersize);
		}
		goto fail;
	}
	pack->packoffset += cksum.headersize;
	pack->packsize -= cksum.headersize;
	if (pack->log != NULL) {
		pack->log("packoffset : %d\n", pack->packoffset);
	}
	if (pack->log != NULL) {
		pack->log("packsize   : %d\n", pack->packsize);
	}
	if (cksum.packcksum != crc_size((u_char *)buf + pack->packoffset, pack->packsize)) {
		if (pack->log != NULL) {
			pack->log("broken data(decrypted)\n");
		}
		goto fail;
	}
	return 0;

fail:
	pack->error = ENCPACK_ERR_DECRYPT;
	return -1;
}

void encpack_print(struct encpack *pack, int (*print)(const char *fmt, ...))
{
	print("    packoffset: %d\n", pack->packoffset);
	print("      packsize: %d\n", pack->packsize);
	print("     packcksum: %u\n", pack->packcksum);
	print("          name: '%s'\n", pack->name);
	print("    strversion: '%s'\n", pack->strversion);
	print("  majorversion: %d\n", pack->majorversion);
	print("  minorversion: %d\n", pack->minorversion);
	print("      distarea: %s\n", pack->distarea);
	print("     timestamp: %ld\n", pack->timestamp);
	print("          date: %s\n", pack->date);
	print("          time: %s\n", pack->time);
}

bool_t xdr_encpack_string(XDR *xdrs, encpack_string *objp)
{
	if (!xdr_string(xdrs, objp, ~0)) {
		return FALSE;
	}
	return TRUE;
}

bool_t xdr_encpack_exheader(XDR *xdrs, struct encpack_exheader *objp)
{
	if (!xdr_int(xdrs, &objp->version)) {
		return FALSE;
	}
	switch (objp->version) {
	case ENCPACK_EXHEADER_V1:
		if (!xdr_encpack_string(xdrs, &objp->u.v1)) {
			return FALSE;
		}
		break;
	default:
		break;
	}
	return TRUE;
}

bool_t xdr_encpack_header(XDR *xdrs, struct encpack_header *objp)
{
	if (!xdr_int(xdrs, &objp->size)) {
		return FALSE;
	}
	if (!xdr_int(xdrs, &objp->packsize)) {
		return FALSE;
	}
	if (!xdr_string(xdrs, &objp->name, ~0)) {
		return FALSE;
	}
	if (!xdr_string(xdrs, &objp->strversion, ~0)) {
		return FALSE;
	}
	if (!xdr_int(xdrs, &objp->majorversion)) {
		return FALSE;
	}
	if (!xdr_int(xdrs, &objp->minorversion)) {
		return FALSE;
	}
	if (!xdr_string(xdrs, &objp->distarea, ~0)) {
		return FALSE;
	}
	if (!xdr_u_long(xdrs, &objp->timestamp)) {
		return FALSE;
	}
	if (!xdr_string(xdrs, &objp->date, ~0)) {
		return FALSE;
	}
	if (!xdr_string(xdrs, &objp->time, ~0)) {
		return FALSE;
	}
	return TRUE;
}

bool_t xdr_encpack_cksum(XDR *xdrs, struct encpack_cksum *objp)
{
	if (!xdr_int(xdrs, &objp->headersize)) {
		return FALSE;
	}
	if (!xdr_int(xdrs, &objp->headercksum)) {
		return FALSE;
	}
	if (!xdr_int(xdrs, &objp->packcksum)) {
		return FALSE;
	}
	return TRUE;
}

u_int crc_size(unsigned char *buf, int size)
{
	struct crc c;

	crc_init(&c);
	crc_update(&c, buf, size);
	return crc_final(&c);
}

#define CRC32_POLY      0x04C11DB7

/* CRC-32 as computed by POSIX cksum. */
void crc_init(struct crc *c)
{
	int i;
	int j;
	u_int r;

	for (i = 0; i < CRC_TABLE_SIZE; i++) {
		r = i << 24;
		for (j = 0; j < 8; j++) {
			if (r & 0x80000000) {
				r = (r << 1) ^ CRC32_POLY;
			} else {
				r <<= 1;
			}
		}
		c->table[i] = r;
	}
	c->crc = 0;
	c->len = 0;
}

void crc_update(struct crc *c, unsigned char *buf, int len)
{
	u_int r;

	r = c->crc;
	c->len += len;
	while (--len >= 0) {
		r = (r << 8) ^ c->table[(r >> 24) ^ *buf++];
	}
	c->crc = r;
}

u_int crc_final(struct crc *c)
{
	int n;
	u_int r;

	n = c->len;
	r = c->crc;
	while (n != 0) {
		r = (r << 8) ^ c->table[(r >> 24) ^ (n & 0xFF)];
		n >>= 8;
	}
	return ~r;
}

#define barrier()   __asm__ __volatile__ ("" : : : "memory")

/* Corrected Block TEA (XXTEA): n > 1 encrypts n words, n < -1 decrypts -n. */
#define MX ((z >> 5 ^ y << 2) + (y >> 3 ^ z << 4) ^ (sum ^ y) + (k[p & 3 ^ e] ^ z))

int btea(u_int *v, int n, u_int *k)
{
	u_int z, y = v[0], sum = 0, e;
	int p, q;

	/* the words are decrypted in place, in a buffer the IOP fills by DMA */
	barrier();

	if (n > 1) {
		z = v[n - 1];
		q = 6 + 52 / n;
		while (q-- > 0) {
			sum += encpack_delta;
			e = (sum >> 2) & 3;
			for (p = 0; p < n - 1; p++) {
				y = v[p + 1];
				z = v[p] += MX;
			}
			y = v[0];
			z = v[n - 1] += MX;
		}
		return 0;
	} else if (n < -1) {
		n = -n;
		q = 6 + 52 / n;
		sum = q * encpack_delta;
		z = v[n - 1];
		while (sum != 0) {
			e = (sum >> 2) & 3;
			for (p = n - 1; p > 0; p--) {
				z = v[p - 1];
				y = v[p] -= MX;
			}
			z = v[n - 1];
			y = v[0] -= MX;
			sum -= encpack_delta;
		}
		return 0;
	}
	return 1;
}
