#ifndef UTIL_H
#define UTIL_H

/*
 * Small helpers: the disc drive, busy waits, strings, the handler of fatal
 * errors, and the size of arrays.
 */

#define ARRAY_COUNT(a)  (sizeof(a) / sizeof((a)[0]))

/* called on a fatal error: panic(), then boot_abort() once main() runs */
extern void (*osd_abort)(const char *fmt, ...);

int cd_init(void);
int cd_stop(void);
void delay(int n);
char *strupr(char *s);
void panic(const char *fmt, ...);

char *str_escape(int size, char *dst, const char *src, char esc, const char *set);

#endif /* UTIL_H */
