/* sysclib: the C library of the IOP kernel. */

#ifndef IOP_SYSCLIB_H
#define IOP_SYSCLIB_H

#include <types.h>
#include <stdarg.h>

typedef unsigned int size_t;

void *memcpy(void *dest, const void *src, size_t n);
void *memset(void *s, int c, size_t n);
int memcmp(const void *s1, const void *s2, size_t n);
char *strchr(const char *s, int c);
int strcmp(const char *s1, const char *s2);
char *strcpy(char *dest, const char *src);
size_t strlen(const char *s);
int strncmp(const char *s1, const char *s2, size_t n);
char *strncpy(char *dest, const char *src, size_t n);
char *strrchr(const char *s, int c);
long strtol(const char *s, char **endptr, int base);
void *memchr(const void *s, int c, size_t n);
void *memmove(void *dest, const void *src, size_t n);
int bcmp(const void *s1, const void *s2, size_t n);
void bcopy(const void *src, void *dest, size_t n);
void bzero(void *s, size_t n);
char *strcat(char *dest, const char *src);
size_t strcspn(const char *s, const char *reject);
char *index(const char *s, int c);
char *rindex(const char *s, int c);
char *strncat(char *dest, const char *src, size_t n);
char *strpbrk(const char *s, const char *accept);
size_t strspn(const char *s, const char *accept);
char *strstr(const char *s, const char *find);
char *strtok(char *s, const char *delim);
char *atob(const char *s, int *result);
unsigned long strtoul(const char *s, char **endptr, int base);
int sprintf(char *buf, const char *format, ...);
int vsprintf(char *buf, const char *format, va_list ap);

/* copy and fill whole words: the addresses and the size are multiples of four */
void *_wmemcopy(void *dest, const void *src, size_t n);
void *_wmemset(void *s, int c, size_t n);

/* the codes prnt() passes to its function besides the characters: before the first and after the last */
#define PRNT_BEGIN          0x200
#define PRNT_END            0x201

/* Formats as printf() does, passing each character to func with arg. */
int prnt(void (*func)(void *arg, int c), void *arg, const char *format, va_list ap);

#endif /* IOP_SYSCLIB_H */
