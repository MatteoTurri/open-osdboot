/* SYSCLIB: the functions on blocks of memory. */

#include <types.h>

void *_wmemcopy(void *dest, const void *src, int n);
void *_wmemset(void *s, int c, int n);

/* a pointer or a size that is a multiple of four */
#define WORD_ALIGNED(x)     (((x) & 3) == 0)

void *memchr(const void *s, int c, int n)
{
	const u_char *p = s;

	if (p != NULL) {
		for (; n > 0; n--) {
			if (*p == (u_char)c) {
				return (void *)p;
			}
			p++;
		}
	}
	return NULL;
}

int memcmp(const void *s1, const void *s2, int n)
{
	const u_char *p1 = s1;
	const u_char *p2 = s2;

	for (; n > 0; n--) {
		u_int c1 = *p1++;

		if (c1 != *p2) {
			return c1 < *p2 ? -1 : 1;
		}
		p2++;
	}
	return 0;
}

void *memcpy(void *dest, const void *src, int n)
{
	u_char *d;
	const u_char *s;

	if (dest == NULL) {
		return NULL;
	}
	if (WORD_ALIGNED((u_int)dest | (u_int)src | n)) {
		return _wmemcopy(dest, src, n);
	}
	d = dest;
	s = src;
	for (; n > 0; n--) {
		*d++ = *s++;
	}
	return dest;
}

void *memmove(void *dest, const void *src, int n)
{
	u_char *d = dest;
	const u_char *s = src;

	if (dest == NULL) {
		return NULL;
	}
	if (d >= s) {
		/* backwards, in case the destination overlaps the end of the source */
		while (--n >= 0) {
			d[n] = s[n];
		}
	} else {
		for (; n > 0; n--) {
			*d++ = *s++;
		}
	}
	return dest;
}

void *memset(void *s, int c, int n)
{
	u_char *p;

	if (s != NULL) {
		/* by words only for zero: _wmemset() stores c as the whole word */
		if (c == 0 && WORD_ALIGNED((u_int)s | n)) {
			return _wmemset(s, 0, n);
		}
		p = s;
		for (; n > 0; n--) {
			*p++ = c;
		}
	}
	return s;
}

int bcmp(const void *s1, const void *s2, int n)
{
	return memcmp(s1, s2, n);
}

void bcopy(const void *src, void *dest, int n)
{
	memmove(dest, src, n);
}

void bzero(void *s, int n)
{
	memset(s, 0, n);
}
