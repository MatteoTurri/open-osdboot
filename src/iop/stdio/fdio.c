/*
 * STDIO: printf and the reading and writing of characters and lines, on a file
 * descriptor of ioman or on the console (0 for input, 1 for output).
 */

#include <types.h>
#include <stdarg.h>
#include <ctype.h>
#include <stdio.h>
#include <sysclib.h>
#include <ioman.h>

#define PRNT_BUF_SIZE       64

/* the output of prnt(), written in pieces of PRNT_BUF_SIZE */
struct prnt_buf {
	short fd;
	short len;
	char buf[PRNT_BUF_SIZE];
};

#define TAB_SIZE            8

/* the most characters fdgets() keeps of a line; past them, it rings the bell on character devices */
#define FDGETS_MAX          125

/* the editing characters of fdgets() */
#define CHAR_LNEXT          0x16    /* ^V: the next character, as it is */
#define CHAR_DEL            0x7f

int column;                 /* the column of the output, for the tab stops; shared by all files */

static void prnt_putc(void *arg, int c)
{
	struct prnt_buf *p = arg;
	int len;

	if (c == PRNT_BEGIN) {
		p->len = 0;
		return;
	}
	if (c == PRNT_END) {
		if (p->len <= 0) {
			return;
		}
		write(p->fd, p->buf, p->len);
		return;
	}
	if (c == '\n') {
		prnt_putc(p, '\r');
	}
	len = ++p->len;
	p->buf[len - 1] = c;
	if (len == PRNT_BUF_SIZE) {
		p->len = 0;
		write(p->fd, p->buf, PRNT_BUF_SIZE);
	}
}

int fdprintf(int fd, const char *format, ...)
{
	struct prnt_buf p;
	va_list ap;

	va_start(ap, format);
	p.fd = fd;
	p.len = 0; /* redundant as written */
	return prnt(prnt_putc, &p, format, ap);
}

int vfdprintf(int fd, const char *format, va_list ap)
{
	struct prnt_buf p;

	p.fd = fd;
	p.len = 0; /* redundant as written */
	return prnt(prnt_putc, &p, format, ap);
}

int printf(const char *format, ...)
{
	struct prnt_buf p;
	va_list ap;

	va_start(ap, format);
	p.fd = STDOUT;
	p.len = 0; /* redundant as written */
	return prnt(prnt_putc, &p, format, ap);
}

int fdputc(int c, int fd)
{
	char buf[1];

	buf[0] = c;
	switch ((char)c) {
	case '\n':
		write(fd, "\r\n", 2);
		column = 0;
		break;
	case '\t':
		write(fd, "        ", TAB_SIZE - (column & (TAB_SIZE - 1)));
		column = (column & ~(TAB_SIZE - 1)) + TAB_SIZE;
		break;
	default:
		if (isprint(c)) {
			column++;
		}
		write(fd, buf, 1);
		break;
	}
	return c;
}

int putchar(int c)
{
	return fdputc(c, STDOUT);
}

int fdputs(const char *s, int fd)
{
	char c;

	if (s == NULL) {
		s = "<NULL>";
	}
	while ((c = *s++) != '\0') {
		fdputc(c, fd);
	}
	return 0;
}

int puts(const char *s)
{
	return fdputs(s, STDOUT);
}

int fdgetc(int fd)
{
	u_char c;

	if (read(fd, &c, 1) != 1) {
		return EOF;
	}
	return c;
}

int getchar(void)
{
	return fdgetc(STDIN);
}

/* what is read from the console is echoed to its output */
#define ECHO_FD(fd)     ((fd) == STDIN ? STDOUT : (fd))

/* echoes a character of the line read, when it comes from a character device (a terminal) */
#define ECHO(fd, c)     { if (GetDevType(fd) & IOP_DT_CHAR) fdputc((c), ECHO_FD(fd)); }

char *fdgets(char *buf, int fd)
{
	char *p;
	char *end;
	char c;

	p = buf;
	end = buf + FDGETS_MAX;
	for (;;) {
		c = fdgetc(fd);
		switch (c) {
		case CHAR_LNEXT:
			c = fdgetc(fd); /* NOTE: bug: stores EOF as 0xff if there is room */
			if (p < end) {
				*p++ = c;
				ECHO(fd, c);
			} else {
				ECHO(fd, '\a');
			}
			break;
		case EOF:    /* NOTE: bug: a byte 0xff ends the line as the end of the file does */
		case '\n':
		case '\r':
			ECHO(fd, '\n');
			*p = '\0';
			return buf;
		case '\b':
		case CHAR_DEL:
			if (buf < p) {
				p--;
				if (GetDevType(fd) & IOP_DT_CHAR) {
					fdputc('\b', ECHO_FD(fd));
					fdputc(' ', ECHO_FD(fd));
					fdputc('\b', ECHO_FD(fd));
				}
			}
			break;
		case '\t':
			c = ' ';
			/* fall through */
		default:
			if (isprint(c) && p < end) {
				*p++ = c;
				ECHO(fd, c);
			} else {
				ECHO(fd, '\a');
			}
			break;
		}
	}
}

char *gets(char *s)
{
	return fdgets(s, STDIN);
}
