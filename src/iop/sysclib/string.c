/*
 * SYSCLIB: the functions on strings, and the conversion of strings to numbers.
 * strcmp() and strncmp() order NULL before any string.
 */

#include <types.h>
#include <ctype.h>

/* what digit_value() returns for a character that is not a digit: more than any base */
#define NOT_A_DIGIT         9999999

int strlen(const char *s);

/* Returns the value of c as a digit of a base up to 36: 0-9, then the letters in either case. */
static int digit_value(char c)
{
	int v;

	if (isdigit(c)) {
		v = c - '0';
	} else if (isalpha(c)) {
		v = _tolower(c) - 'a' + 10;
	} else {
		v = NOT_A_DIGIT;
	}
	return v;
}

char *strcat(char *dest, const char *src)
{
	char *p;

	if (dest == NULL || src == NULL) {
		return NULL;
	}
	/* skip strings that share their terminator */
	if (dest + strlen(dest) != src + strlen(src)) {
		p = dest;
		while (*dest++ != '\0') {
		}
		dest--;
		while ((*dest++ = *src++) != '\0') {
		}
		return p;
	}
	return NULL;
}

char *strchr(const char *s, int c)
{
	if (s == NULL) {
		return NULL;
	}
	do {
		if (*s == (char)c) {
			return (char *)s;
		}
	} while (*s++ != '\0');
	return NULL;
}

int strcmp(const char *s1, const char *s2)
{
	/* NULL is equal to NULL and less than any string */
	if (s1 == NULL || s2 == NULL) {
		if (s1 == s2) {
			return 0;
		}
		if (s1 == NULL) {
			return -1;
		}
		return 1;
	}
	while (*s1 == *s2++) {
		if (*s1++ == '\0') {
			return 0;
		}
	}
	return *s1 - s2[-1];
}

char *strcpy(char *dest, const char *src)
{
	char *p;

	if (dest == NULL || src == NULL) {
		return NULL;
	}
	p = dest;
	while ((*dest++ = *src++) != '\0') {
	}
	return p;
}

int strcspn(const char *s, const char *reject)
{
	const char *start = s;
	const char *p;

	for (; *s != '\0'; s++) {
		for (p = reject; *p != '\0'; p++) {
			if (*p == *s) {
				break;
			}
		}
		if (*p != '\0') {
			break;
		}
	}
	return s - start;
}

char *index(const char *s, int c)
{
	if (s == NULL) {
		return NULL;
	}
	do {
		if (*s == (char)c) {
			return (char *)s;
		}
	} while (*s++ != '\0');
	return NULL;
}

char *rindex(const char *s, int c)
{
	const char *start = s;

	if (s == NULL) {
		return NULL;
	}
	while (*s++ != '\0') {
	}
	s--;
	/* backwards from the terminating zero, which is found too */
	do {
		if (*s == (char)c) {
			return (char *)s;
		}
	} while (s-- > start);
	return NULL;
}

int strlen(const char *s)
{
	int n = 0;

	if (s == NULL) {
		return 0;
	}
	while (*s++ != '\0') {
		n++;
	}
	return n;
}

char *strncat(char *dest, const char *src, int n)
{
	char *p;

	if (dest == NULL || src == NULL) {
		return NULL;
	}
	p = dest;
	while (*dest++ != '\0') {
	}
	dest--;
	while ((*dest++ = *src++) != '\0') { /* NOTE: bug: reads src[n] if no earlier NUL */
		if (--n < 0) {
			dest[-1] = '\0';
			break;
		}
	}
	return p;
}

int strncmp(const char *s1, const char *s2, int n)
{
	/* NULL is equal to NULL and less than any string */
	if (s1 == NULL || s2 == NULL) {
		if (s1 == s2) {
			return 0;
		}
		if (s1 == NULL) {
			return -1;
		}
		return 1;
	}
	while (--n >= 0) {
		if (*s1 != *s2++) {
			break;
		}
		if (*s1++ == '\0') {
			return 0;
		}
	}
	if (n < 0) {
		return 0;
	}
	return *s1 - s2[-1];
}

char *strncpy(char *dest, const char *src, int n)
{
	char *p;
	int i;

	if (dest == NULL || src == NULL) {
		return NULL;
	}
	p = dest;
	for (i = 0; i < n; i++) {
		if ((*dest++ = *src++) == '\0') {
			/* pad with zeros up to n */
			for (i++; i < n; i++) {
				*dest++ = '\0';
			}
			return p;
		}
	}
	return p;
}

char *strpbrk(const char *s, const char *accept)
{
	const char *p;

	for (; *s != '\0'; s++) {
		for (p = accept; *p != '\0'; p++) {
			if (*p == *s) {
				return (char *)s;
			}
		}
	}
	return NULL;
}

char *strrchr(const char *s, int c)
{
	const char *start = s;

	if (s == NULL) {
		return NULL;
	}
	while (*s++ != '\0') {
	}
	s--;
	/* backwards from the terminating zero, which is found too */
	do {
		if (*s == (char)c) {
			return (char *)s;
		}
	} while (s-- > start);
	return NULL;
}

int strspn(const char *s, const char *accept)
{
	const char *start = s;
	const char *p;

	for (; *s != '\0'; s++) {
		for (p = accept; *p != '\0'; p++) {
			if (*p == *s) {
				break;
			}
		}
		if (*p == '\0') {
			break;
		}
	}
	return s - start;
}

char *strstr(const char *s, const char *find)
{
	const char *p1;
	const char *p2;

	if (*find == '\0') {
		return (char *)s;
	}
	for (; *s != '\0'; s++) {
		for (p1 = s, p2 = find;; p1++, p2++) {
			if (*p2 == '\0') {
				return (char *)s;
			}
			if (*p1 == '\0') {
				return NULL;
			}
			if (*p1 != *p2) {
				break;
			}
		}
	}
	return NULL;
}

char *strtok(char *s, const char *delim)
{
	static char *last = NULL;
	const char *p;
	char *tok;
	char c;
	int found;

	if (s == NULL) {
		s = last;
		if (s == NULL) {
			return NULL;
		}
	}
	/* skip the delimiters before the token */
	while ((c = *s++) != '\0') {
		found = 0;
		for (p = delim; *p != '\0'; p++) {
			if (*p == c) {
				found = 1;
				break;
			}
		}
		if (!found) {
			break;
		}
	}
	if (c == '\0') {
		last = NULL;
		return NULL;
	}
	tok = s - 1;
	/* Replace the delimiter and resume at the following byte. */
	while ((c = *s++) != '\0') {
		for (p = delim; *p != '\0'; p++) {
			if (*p == c) {
				s[-1] = '\0';
				last = s;
				return tok;
			}
		}
	}
	last = NULL;
	return tok;
}

/* A prefix overrides even an explicit base. */
#define PARSE_BASE(s, base) do { \
	if ((base) < 2 || (base) > 36) { \
		(base) = 0; \
	} \
	if ((base) == 0) { \
		(base) = 10; \
	} \
	if (*(s) == '0') { \
		(s)++; \
		switch (*(s)) { \
		case 'X': \
		case 'x': \
			(s)++; \
			(base) = 16; \
			break; \
		case 'B': \
		case 'b': \
			(s)++; \
			(base) = 2; \
			break; \
		} \
	} else if (_toupper(*(s)) == 'O') { \
		(s)++; \
		(base) = 8; \
	} \
} while (0)

/*
 * Takes any number of '-' before the digits, each one flipping the sign, and no
 * '+'. A base outside 2-36, 0 included, is 10; in any base the prefixes 0x or
 * 0X make it 16, 0b or 0B 2, and o or O 8.
 */
long strtol(const char *s, char **endptr, int base)
{
	int sign = 1;
	long n = 0;
	int d;

	if (s == NULL) {
		return n;
	}
	while (isspace(*s)) {
		s++;
	}
	while (*s == '-') {
		s++;
		sign = -sign;
	}
	PARSE_BASE(s, base);
	while ((d = digit_value(*s++)) < base) {
		n *= base; /* NOTE: bug: overflow goes unchecked */
		n += d;
	}
	s--;
	if (endptr != NULL) {
		*endptr = (char *)s;
	}
	return n * sign;
}

char *atob(const char *s, int *result)
{
	char *end;

	*result = strtol(s, &end, 10);
	return end;                 /* NOTE: bug: for a NULL s, strtol() leaves end unset */
}

u_long strtoul(const char *s, char **endptr, int base)
{
	u_long n = 0;
	u_int d;

	if (s != NULL) {
		while (isspace(*s)) {
			s++;
		}
		PARSE_BASE(s, base);
		while ((d = digit_value(*s++)) < base) {
			n *= base; /* NOTE: bug: overflow goes unchecked */
			n += d;
		}
		s--;
		if (endptr != NULL) {
			*endptr = (char *)s;
		}
	}
	return n;
}
