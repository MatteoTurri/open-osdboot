/* libkernl 2340: a small printf for debug output, to the EE serial port or, a
 * line at a time, to the debugger console through DECI2. */

#include <eekernel.h>
#include <eeregs.h>
#include <deci2.h>
#include <stdarg.h>

#define DECI2_LINE  0x80

#define SIO_ISR_TXFULL  0x8000          /* the transmit FIFO is full */

#define DOUBLE_FRAC_BITS 52
#define DOUBLE_EXP_BIAS 1023
#define MAX_DIGITS 31

typedef void (*PutcharFunc)(int c);

void serialPutchar(int c);

static int count = 0;
static PutcharFunc _putchar = serialPutchar;
extern char linebuf[DECI2_LINE];

int kputchar(int c)
{
	while (*SIO_ISR & SIO_ISR_TXFULL) {
	}
	*SIO_TXFIFO = c;
	return c;
}

void deci2Putchar(int c)
{
	if (count >= DECI2_LINE - 2) {
		count = 0;
		linebuf[DECI2_LINE - 1] = 0;
		kputs(linebuf);
	}
	if (c == '\n') {
		linebuf[count] = c;
		linebuf[count + 1] = 0;
		count = 0;
		kputs(linebuf);
		return;
	}
	linebuf[count++] = c;
}

void serialPutchar(int c)
{
	if (c == '\n') {
		kputchar('\r');
		kputchar('\n');
	} else {
		kputchar(c);
	}
}

/* Interprets d as the bits of a double, ignoring the sign. */
int ftoi(u_long d)
{
	long exp;

	exp = (d << 1) >> (DOUBLE_FRAC_BITS + 1);
	exp -= DOUBLE_EXP_BIAS + DOUBLE_FRAC_BITS;
	if (exp < -(DOUBLE_FRAC_BITS + 1)) {
		return 0;
	}
	if (exp >= 13) {
		return 9999; /* overflow sentinel */
	}
	d = (d << 12) >> 12; /* discard sign and exponent */
	d |= 1L << DOUBLE_FRAC_BITS;
	if (exp < 0) {
		exp = -exp;
		d >>= exp - 2;
		if ((d & 3) == 3) {
			d = (d >> 2) + 1;
		} else {
			d >>= 2;
		}
	} else {
		d <<= exp;
	}
	return d;
}

void printfloat(double d)
{
	int exp = 0;
	int digits;

	if (d < 0.0) {
		d = -d;
		_putchar('-');
	}
	if (d < 0.1) {
		while (d < 0.1) {
			d *= 10.0;
			exp--;
		}
	} else if (d >= 1.0) {
		while (d >= 1.0) {
			d /= 10.0;
			exp++;
		}
	}
	digits = ftoi(d * 1000000.0); /* NOTE: bug: conversion to u_long loses the double bit pattern */
	kprintf("0.%d", digits);
	if (exp >= 0) {
		kprintf("e+%d", exp);
	} else {
		kprintf("e%d", exp);
	}
}

#define GET_UNSIGNED(ap, lflag, uval) \
    { \
        if (lflag == 'l') { \
            uval = va_arg(ap, u_long); \
        } else if (lflag == 'h') { \
            uval = va_arg(ap, u_short); \
        } else { \
            uval = va_arg(ap, u_int); \
        } \
    }

#define PRINT_DIGITS(p, pad) \
    { \
        if (pad && pad < p) { \
            p = pad; \
        } \
        while (*p) { \
            _putchar(*p++); \
        } \
    }

void _printf(const char *fmt, va_list ap)
{
	char buf[MAX_DIGITS + 1];
	char *p, *pad, *s;
	u_long uval;
	long val;
	float f;
	int lflag;
	int width;
	char c1, c2;

	while (*fmt) {
		pad = 0;
		lflag = 0;
		if (*fmt == '%') {
again:
			fmt++;
			switch (*fmt) {
			case '0':
				c1 = fmt[1];
				c2 = fmt[2];
				width = c1 - '0';
				if (c1 >= '0' && c1 <= '9') {
					if (c2 >= '0' && c2 <= '9') {
						width = width * 10 + (c2 - '0');
						fmt += 2;
						if (width > MAX_DIGITS) {
							width = MAX_DIGITS;
						}
					} else {
						fmt++;
					}
					pad = &buf[MAX_DIGITS - width];
					for (; width > 0; width--) {
						buf[MAX_DIGITS - width] = '0';
					}
				}
				goto again;
			case 'l':
				lflag = 'l';
				goto again;
			case 'h':
				lflag = 'h';
				goto again;
			case 'o':
				GET_UNSIGNED(ap, lflag, uval);
				p = &buf[MAX_DIGITS];
				*p = 0;
				if (uval == 0) {
					*--p = '0';
				} else {
					while (uval) {
						*--p = (uval & 7) + '0';
						uval >>= 3;
					}
				}
				PRINT_DIGITS(p, pad);
				break;
			case 'x':
				GET_UNSIGNED(ap, lflag, uval);
				p = &buf[MAX_DIGITS];
				*p = 0;
				if (uval == 0) {
					*--p = '0';
				} else {
					while (uval) {
						if ((uval & 0xf) < 10) {
							*--p = (uval & 0xf) + '0';
						} else {
							*--p = (uval & 0xf) + 'a' - 10;
						}
						uval >>= 4;
					}
				}
				PRINT_DIGITS(p, pad);
				break;
			case 'd':
				if (lflag == 'l') {
					val = va_arg(ap, long);
				} else if (lflag == 'h') {
					val = va_arg(ap, short);
				} else {
					val = va_arg(ap, int);
				}
				p = &buf[MAX_DIGITS];
				*p = 0;
				if (val == 0) {
					*--p = '0';
				} else {
					if (val < 0) {
						val = -val; /* NOTE: bug: LONG_MIN stays negative */
						_putchar('-');
					}
					while (val) {
						*--p = val % 10 + '0';
						val /= 10;
					}
				}
				PRINT_DIGITS(p, pad);
				break;
			case 'u':
				GET_UNSIGNED(ap, lflag, uval);
				p = &buf[MAX_DIGITS];
				*p = 0;
				if (uval == 0) {
					*--p = '0';
				} else {
					while (uval) {
						*--p = uval % 10 + '0';
						uval /= 10;
					}
				}
				PRINT_DIGITS(p, pad);
				break;
			case 'e':
			case 'f':
				f = va_arg(ap, float); /* NOTE: bug: callers pass a double, of which half is read */
				if (f == 0.0f) {
					_putchar('0');
				} else {
					printfloat(f);
				}
				break;
			case 's':
				s = va_arg(ap, char *);
				if (*s == 0) { /* NOTE: bug: tests for an empty string instead of a null pointer */
					_putchar('(');
					_putchar('n');
					_putchar('u');
					_putchar('l');
					_putchar('l');
					_putchar(')');
				} else {
					for (p = s; *p; p++) {
						_putchar(*p);
					}
				}
				break;
			case 'c':
				val = va_arg(ap, char);
				_putchar(val);
				break;
			}
		} else {
			_putchar(*fmt);
		}
		fmt++;
	}
}

void kprintf(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	_printf(fmt, ap);
	va_end(ap);
}

void scePrintf(const char *fmt, ...)
{
	va_list ap;
	PutcharFunc putc;

	putc = _putchar;
	_putchar = deci2Putchar;
	va_start(ap, fmt);
	_printf(fmt, ap);
	va_end(ap);
	_putchar = putc;
}
