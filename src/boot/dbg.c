/*
 * Console and serial debug output with timestamps based on vertical blanks.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "dbg.h"
#include "cpu.h"
#include "gfx/vbl.h"

/* SIO registers, through the uncached segment. */
#define SIO_ISR         ((volatile unsigned int *)0xb000f130)
#define SIO_TXFIFO      ((volatile unsigned char *)0xb000f180)
#define SIO_RXFIFO      ((volatile unsigned char *)0xb000f1c0)

/* SIO_ISR: the bytes in the FIFOs */
#define SIO_ISR_RXCOUNT 0x0f00
#define SIO_ISR_TXCOUNT 0xf000
#define SIO_ISR_TXFULL  0x8000

/* the time in front of a line: seconds and hundredths, counted in frames */
#define VBL_PER_SEC     60
#define DBG_STAMP_LEN   6       /* "ss:hh " */

int dbg_flags = DBG_CONSOLE | DBG_SIO | DBG_FLAG_08;
static int dbg_newline = 1;
static int dbg_first = 1;      /* no message yet */

int dbg_clrflags(int flags)
{
	int old = dbg_flags;

	dbg_flags &= ~flags;
	return old;
}

int dbg_printf(const char *fmt, ...)
{
	unsigned char buf[DBG_BUF_SIZE];
	va_list ap;
	unsigned char *p;
	int t;

	t = vbl_getcount();
	if (dbg_newline) {
		if (dbg_first) {
			vbl_reset();
			dbg_first = 0;
		}
		sprintf(buf, "%02d:%02d ", t / VBL_PER_SEC, t % VBL_PER_SEC * 100 / VBL_PER_SEC);
		p = buf + DBG_STAMP_LEN; /* NOTE: bug: a three-digit seconds count loses the separator space */
	} else {
		p = buf;
	}
	va_start(ap, fmt);
	vsprintf(p, fmt, ap);
	va_end(ap);
	dbg_newline = *p != '\0' && p[strlen(p) - 1] == '\n';
	if (dbg_flags & DBG_CONSOLE) {
		printf("%s", buf);
	}
	if (dbg_flags & DBG_SIO) {
		sio_puts(buf);
	}
	return 0;
}

int sio_getc(void)
{
	while ((*SIO_ISR & SIO_ISR_RXCOUNT) == 0) {
	}
	return *SIO_RXFIFO;
}

int sio_putc(char c)
{
	int sr;

	sr = cpu_get_status();
	cpu_set_status(sr & ~SR_KERNEL_DI);
	while ((*SIO_ISR & SIO_ISR_TXCOUNT) == SIO_ISR_TXFULL) {
	}
	*SIO_TXFIFO = c;
	cpu_set_status(sr);
	return c;
}

void sio_puts(const char *s)
{
	for (; *s != '\0'; s++) {
		sio_putc(*s);
		if (*s == '\n') {
			sio_putc('\r');
		}
	}
}

/* Unused stub. */
void func_01013078(void)
{}
