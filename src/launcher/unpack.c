/*
 * The packed OSDSYS starts with the unpacked size in bytes (little-endian).
 * Each big-endian group header holds 30 flags, high bit first (one for a
 * reference, zero for a literal), and two bits for the reference format.
 */

#include <eetypes.h>
#include "launcher.h"

struct unpack_state {
	u_int size;         /* of the unpacked data */
	u_int flags;        /* flag bits of the current group, next one on top */
	int lenbits;        /* extra length bits taken from the distance */
	int shift;          /* to get the length out of a reference */
	int mask;           /* to get the distance out of a reference */
	u_char *in;
};

#define UNPACK_GROUP          30
#define UNPACK_REF            0x80000000
#define UNPACK_LENBITS_MASK   0x03
#define UNPACK_MAX_DIST_BITS  14
#define UNPACK_MINLEN         3

static struct unpack_state unpack_st;

void unpack_init(u_char *src)
{
	unpack_st.size = *(u_int *)src;
	unpack_st.in = src + sizeof(u_int);
}

void unpack_getflags(void)
{
	unpack_st.flags = *unpack_st.in++ << 8;
	unpack_st.flags = (unpack_st.flags | *unpack_st.in++) << 8;
	unpack_st.flags = (unpack_st.flags | *unpack_st.in++) << 8;
	unpack_st.flags = unpack_st.flags | *unpack_st.in++;
	unpack_st.lenbits = unpack_st.flags & UNPACK_LENBITS_MASK;
	unpack_st.shift = UNPACK_MAX_DIST_BITS - unpack_st.lenbits;
	unpack_st.mask = ((1 << UNPACK_MAX_DIST_BITS) - 1) >> unpack_st.lenbits;
}

void unpack_decode(u_char *dst)
{
	u_char *out = dst;
	u_char *from;
	int count = 0;
	u_int code, len, n;

	for (;;) {
		if (count == 0) {
			count = UNPACK_GROUP;
			unpack_getflags();
		}
		code = *unpack_st.in++;
		if (unpack_st.flags & UNPACK_REF) {
			/* big-endian word with length minus three above distance minus one */
			n = *unpack_st.in++;
			code <<= 8;
			code |= n;
			n = code & unpack_st.mask;
			n++;
			from = out - n;
			len = code >> unpack_st.shift;
			len += UNPACK_MINLEN - 1;
			*out++ = *from++;
			for (; len != 0; len--) {
				*out++ = *from++;
			}
		} else {
			*out++ = code;
		}
		if (out - dst == unpack_st.size || out - dst > unpack_st.size) {
			break;
		}
		count--;
		unpack_st.flags <<= 1;
	}
}

/* Returns the size from the header, in bytes. */
int unpack(u_char *src, u_char *dst)
{
	unpack_init(src);
	unpack_decode(dst);
	return unpack_st.size;
}

int unpack_size(u_char *src)
{
	unpack_init(src);
	return unpack_st.size;
}
