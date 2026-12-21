/*
 * Small helpers: getting the disc drive ready, busy waits, upper-casing
 * strings, and the handler that stops everything on a fatal error.
 */

#include <stdarg.h>
#include <stdio.h>
#include <ctype.h>
#include <eekernel.h>
#include <libcdvd.h>
#include "dbg.h"
#include "util.h"

void (*osd_abort)(const char *fmt, ...) = panic;

/* Waits for disc detection and selects CD or DVD mode for PS2 media. */
int cd_init(void)
{
	int mode;

	mode = -1;
	sceCdInit(SCECdINIT);
	do {
		switch (sceCdGetDiskType()) {
		case SCECdPS2DVD:
			mode = SCECdDVD;
			break;
		case SCECdPS2CD:
		case SCECdPS2CDDA:
			mode = SCECdCD;
			break;
		case SCECdDETCT:
			continue;
		default:
			return -1;
		}
		break;
	} while (mode == -1);
	if (sceCdMmode(mode)) {
		sceCdSync(1);
	}
	sceCdDiskReady(0);
	return 0;
}

int cd_stop(void)
{
	sceCdStop();
	sceCdSync(0);
	return 0;
}

/* loop iterations per delay unit */
#define DELAY_SPINS     50

/* Spins with interrupts off. */
void delay(int n)
{
	volatile unsigned int i;
	unsigned int count;
	int intr;

	count = n * DELAY_SPINS;
	i = 0;
	intr = DI();
	while (i++ < count) {
	}
	if (intr) {
		EI();
	}
}

char *strupr(char *s)
{
	char *p;

	for (p = s; *p != '\0'; p++) {
		*p = toupper(*p);
	}
	return s;
}

void panic(const char *fmt, ...)
{
	char buf[DBG_BUF_SIZE];
	va_list ap;

	va_start(ap, fmt);
	vsprintf(buf, fmt, ap);
	va_end(ap);
	dbg_printf("%s\n", buf);
	DI();
	for (;;) {
	}
}
