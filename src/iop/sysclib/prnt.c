/*
 * SYSCLIB: prnt(), the formatting of printf() for any output: each character
 * goes to a function of the caller. The conversions of BSD's vfprintf(),
 * without floating point.
 */

#include <types.h>
#include <stdarg.h>
#include <ctype.h>
#include <sysclib.h>

/* room for the digits of a number */
#define BUF                 21

/* the flags of a conversion */
#define LONGINT             0x01    /* l */
#define LONGDBL             0x02    /* L */
#define SHORTINT            0x04    /* h */
#define ALT                 0x08    /* # */
#define LADJUST             0x10    /* - */
#define ZEROPAD             0x20    /* 0 */
#define HEXPREFIX           0x40    /* 0x or 0X before the digits */

#define SARG()  (flags & LONGINT ? va_arg(ap, long) : \
                 flags & SHORTINT ? (long)va_arg(ap, short) : (long)va_arg(ap, int))
#define UARG()  (flags & LONGINT ? va_arg(ap, u_long) : \
                 flags & SHORTINT ? (u_long)va_arg(ap, short) : (u_long)va_arg(ap, u_int))

/* the table of the classes covers only the characters 0-127 */
#define is_digit(c)         ((c) >= 0 && isdigit(c))

/* Sends PRNT_BEGIN and PRNT_END around the characters and returns their count. */
int prnt(void (*func)(void *arg, int c), void *arg, const char *format, va_list ap)
{
	const char *fmt;
	char *cp;
	int flags;
	int ret;
	int width;
	int prec;
	char sign;
	u_long _ulong;
	int base;
	int dprec;
	int fieldsz;
	int realsz;
	int size;
	int fpprec;             /* zeros after the digits, for floating point: always none */
	const char *xdigs;
	int n;
	char buf[BUF];

	if (format == NULL) {
		return 0;
	}
	fmt = format;
	xdigs = "0123456789abcdef";
	(*func)(arg, PRNT_BEGIN);
	ret = 0;
	for (;; fmt++) {
		if (*fmt == '\0') {
			goto done;
		}
		if (*fmt != '%') {
			(*func)(arg, *fmt);
			ret++;
			continue;
		}
		flags = 0;
		dprec = 0;
		fpprec = 0;
		width = 0;
		prec = -1;
		sign = '\0';
rflag:
		switch (*++fmt) {
		case ' ':
			if (!sign) {
				sign = ' ';
			}
			goto rflag;
		case '#':
			flags |= ALT;
			goto rflag;
		case '*':
			if ((width = va_arg(ap, int)) >= 0) {
				goto rflag;
			}
			width = -width;
			/* fall through */
		case '-':
			flags |= LADJUST;
			goto rflag;
		case '+':
			sign = '+';
			goto rflag;
		case '.':
			if (*++fmt == '*') {
				n = va_arg(ap, int);
				prec = n < 0 ? -1 : n;
				goto rflag;
			}
			n = 0;
			while (is_digit(*fmt)) {
				n = 10 * n + (*fmt++ - '0');
			}
			fmt--;
			prec = n < 0 ? -1 : n;
			goto rflag;
		case '0':
			flags |= ZEROPAD;
			goto rflag;
		case '1':
		case '2':
		case '3':
		case '4':
		case '5':
		case '6':
		case '7':
		case '8':
		case '9':
			n = 0;
			do {
				n = 10 * n + (*fmt++ - '0');
			} while (is_digit(*fmt));
			width = n;
			fmt--;
			goto rflag;
		case 'L':
			flags |= LONGDBL; /* redundant as written */
			goto rflag;
		case 'h':
			flags |= SHORTINT;
			goto rflag;
		case 'l':
			flags |= LONGINT;
			goto rflag;
		case 'c':
			*(cp = buf) = va_arg(ap, int);
			size = 1;
			sign = '\0';
			goto output;
		case 'D':
			flags |= LONGINT;
			/* fall through */
		case 'd':
		case 'i':
			_ulong = SARG();    /* NOTE: bug: with h, the high half of the int argument */
			if ((long)_ulong < 0) {
				_ulong = -_ulong;
				sign = '-';
			}
			base = 10;
			goto number;
		case 'n':           /* the number of characters so far, into an argument */
			if (flags & LONGINT) {
				*va_arg(ap, long *) = ret;
			} else if (flags & SHORTINT) {
				*va_arg(ap, short *) = ret;
			} else {
				*va_arg(ap, int *) = ret;
			}
			continue;
		case 'O':
			flags |= LONGINT;
			/* fall through */
		case 'o':
			_ulong = UARG();    /* NOTE: bug: with h, the high half of the int argument */
			base = 8;
			goto nosign;
		case 'p':
			_ulong = (u_long)va_arg(ap, void *);
			base = 16;
			goto nosign;
		case 's':
			if ((cp = va_arg(ap, char *)) == NULL) {
				cp = "(null)";
			}
			if (prec >= 0) {
				char *p = memchr(cp, 0, prec);

				if (p != NULL) {
					size = p - cp;
					if (size > prec) { /* redundant as written */
						size = prec;
					}
				} else {
					size = prec;
				}
			} else {
				size = strlen(cp);
			}
			sign = '\0';
			goto output;
		case 'U':
			flags |= LONGINT;
			/* fall through */
		case 'u':
			_ulong = UARG();
			base = 10;
			goto nosign;
		case 'X':
			xdigs = "0123456789ABCDEF";
			/* fall through */
		case 'x':
			_ulong = UARG();
			base = 16;
			if (flags & ALT && _ulong != 0) {
				flags |= HEXPREFIX;
			}
nosign:
			sign = '\0';
number:
			if ((dprec = prec) >= 0) {
				flags &= ~ZEROPAD;
			}
			cp = buf + BUF;
			if (_ulong != 0 || prec != 0) { /* NOTE: bug: zero leaves %#.0o empty and %.0X can affect %x */
				do {
					*--cp = xdigs[_ulong % base];
					_ulong /= base;
				} while (_ulong);
				xdigs = "0123456789abcdef";
				if (flags & ALT && base == 8 && *cp != '0') {
					*--cp = '0';
				}
			}
			size = buf + BUF - cp;
output:
			fieldsz = size + fpprec;
			if (sign) {
				fieldsz++;
			}
			if (flags & HEXPREFIX) {
				fieldsz += 2;
			}
			realsz = dprec > fieldsz ? dprec : fieldsz; /* NOTE: bug: precision counts sign and prefix */

			/* right-adjusting blank padding */
			if ((flags & (LADJUST | ZEROPAD)) == 0 && width) {
				for (n = realsz; n < width; n++) {
					(*func)(arg, ' ');
				}
			}
			/* prefix */
			if (sign) {
				(*func)(arg, sign);
			}
			if (flags & HEXPREFIX) {
				(*func)(arg, '0');
				(*func)(arg, *fmt);
			}
			/* right-adjusting zero padding */
			if ((flags & (LADJUST | ZEROPAD)) == ZEROPAD) {
				for (n = realsz; n < width; n++) {
					(*func)(arg, '0');
				}
			}
			/* leading zeros from the precision */
			for (n = fieldsz; n < dprec; n++) {
				(*func)(arg, '0');
			}
			/* the string or the number */
			for (n = size; --n >= 0;) {
				(*func)(arg, *cp++);
			}
			while (--fpprec >= 0) { /* redundant as written */
				(*func)(arg, '0');
			}
			/* left-adjusting padding */
			if (flags & LADJUST) {
				for (n = realsz; n < width; n++) {
					(*func)(arg, ' ');
				}
			}
			ret += width > realsz ? width : realsz;
			break;
		case '\0':
done:
			(*func)(arg, PRNT_END);
			return ret;
		default: /* not a conversion: the character itself */
			(*func)(arg, *fmt);
			ret++;
			break;
		}
	}
}
