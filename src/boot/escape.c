/*
 * Copying a string with the characters of a set escaped.
 */

#include <stddef.h>
#include <string.h>
#include "util.h"

/* Copies src to dst, putting esc before each character found in set.
   Returns the end of dst, or NULL when it does not fit in size bytes. */
char *str_escape(int size, char *dst, const char *src, char esc, const char *set)
{
	int n = 1;

	while (*src != '\0') {
		if (strchr(set, *src) != NULL) {
			if (n++ >= size) {
				return NULL;
			}
			*dst++ = esc;
		}
		if (n++ >= size) {
			return NULL;
		}
		*dst++ = *src++;
	}
	*dst = '\0';
	return dst;
}
