/* stdio: console and file input and output of the IOP. */

#ifndef IOP_STDIO_H
#define IOP_STDIO_H

#include <stdarg.h>

#define EOF     (-1)

/* the fd functions work on a file of ioman */
int printf(const char *format, ...);
int getchar(void);
int putchar(int c);
int puts(const char *s);
char *gets(char *s);
int fdprintf(int fd, const char *format, ...);
int fdgetc(int fd);
int fdputc(int c, int fd);
int fdputs(const char *s, int fd);
char *fdgets(char *buf, int fd);
int vfdprintf(int fd, const char *format, va_list ap);

#endif /* IOP_STDIO_H */
