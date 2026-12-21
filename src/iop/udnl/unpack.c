/*
 * UDNL: the unpacking of the image of the modules. The image is an LZ77
 * stream XORed with a key repeated over it, after a header: the size of the
 * image unpacked, the length of the stream unpacked, the length of the key,
 * a word, then the key.
 */

#include <types.h>
#include "udnl.h"

/* the items of a group, the bits of its flag word less the two of its mode */
#define GROUP       30
#define REF         0x80000000  /* the flag of the next item: a reference */
/* a reference: length - 3 above, distance - 1 below the shift of the mode */
#define DIST_BITS   14

struct unpack {
	u_int size;
	u_int flags;                /* of the group, shifted to the next item */
	u_int mode;
	u_int shift;
	u_int mask;
	u_char *src;
	u_int length;
	u_int keylen;
	u_char *key;                /* the next byte of the key */
	u_char *keystart;
	u_char *keyend;
	u_int last;                 /* the low byte of the fourth word of the header */
};

static inline int getbyte(struct unpack *st)
{
	int c = *st->src++ ^ *st->key++;

	if (st->keyend == st->key)
		st->key = st->keystart;
	return c;
}

/* Unpacks the image at packed into buf; returns the size of the image. */
int UnpackImage(void *packed, void *buf)
{
	struct unpack s, *st;
	u_char *start, *out, *p;
	u_int ref;
	int c;
	int count, n;

	count = 0;
	st = &s;
	st->src = packed;
	st->size = *(u_int *)st->src;
	st->src += 4;
	st->length = *(u_int *)st->src;
	st->src += 4;
	st->keylen = *(u_int *)st->src;
	st->src += 4;
	st->last = *st->src;        /* redundant as written */
	st->src += 4;
	st->key = st->src;
	st->keystart = st->src;
	st->src += st->keylen;
	st->keyend = st->src;
	/* the stream unpacks into the end of the size of the image in buf */
	start = (u_char *)buf + st->size - st->length;
	out = start;
	for (;;) {
		if (count == 0) {
			count = GROUP;
			st->flags = getbyte(st) << 8;
			st->flags = (st->flags | getbyte(st)) << 8;
			st->flags = (st->flags | getbyte(st)) << 8;
			st->flags |= getbyte(st);
			st->mode = st->flags & 3;
			st->shift = DIST_BITS - st->mode;
			st->mask = ((1 << DIST_BITS) - 1) >> st->mode;
		}
		c = getbyte(st);
		if (st->flags & REF) {
			ref = c << 8 | getbyte(st);
			p = out - ((ref & st->mask) + 1);
			n = (ref >> st->shift) + 2;
			*out++ = *p++;
			while (n != 0) {
				n--;
				*out++ = *p++;
			}
		} else
			*out++ = c;
		if (out - start >= st->length)
			break;
		count--;
		st->flags <<= 1;
	}
	return st->size;
}

/* Returns the size of the image at packed, unpacked. */
int UnpackedSize(void *packed)
{
	return *(int *)packed;
}
