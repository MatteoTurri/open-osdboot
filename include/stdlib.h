#ifndef _STDLIB_H
#define _STDLIB_H

#include <stddef.h>

typedef struct {
	int quot;
	int rem;
} div_t;

void *malloc(size_t size);
void *calloc(size_t n, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);
int atoi(const char *s);
long strtol(const char *s, char **end, int base);
div_t div(int numer, int denom);

#endif /* _STDLIB_H */
