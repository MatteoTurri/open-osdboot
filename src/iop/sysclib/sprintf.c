/* SYSCLIB: sprintf() and vsprintf(), prnt() into a buffer. */

#include <types.h>
#include <stdarg.h>
#include <sysclib.h>

/* prnt() passes the characters below this, and its codes PRNT_BEGIN and PRNT_END above */
#define PRNT_CHAR_END       0x100

/* Stores c at *arg, the pointer into the buffer, and terminates the string at each code. */
static void sprintf_putc(void *arg, int c)
{
	char **p = arg;

	if (c < PRNT_CHAR_END) {
		*(*p)++ = c;
	} else {
		**p = '\0';
	}
}

int sprintf(char *buf, const char *format, ...)
{
	char *p = buf;
	va_list ap;
	int n;

	va_start(ap, format);
	n = prnt(sprintf_putc, &p, format, ap);
	va_end(ap);
	return n;
}

int vsprintf(char *buf, const char *format, va_list ap)
{
	char *p = buf;

	return prnt(sprintf_putc, &p, format, ap);
}
