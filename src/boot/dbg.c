/*
 * Console and serial debug output with timestamps based on vertical blanks;
 * in a debug build also the log on the boot screen, and the colors of the
 * steps before it.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <eetypes.h>
#include <eekernel.h>
#include <libgraph.h>
#include "dbg.h"
#include "cpu.h"
#include "gfx/gs.h"
#include "gfx/vbl.h"
#include "ui/ui.h"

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

#if OSDBOOT_DEBUG
int dbg_flags = DBG_CONSOLE | DBG_SIO | DBG_FLAG_08 | DBG_SCREEN;
#else
int dbg_flags = DBG_CONSOLE | DBG_SIO | DBG_FLAG_08;
#endif
static int dbg_newline = 1;
static int dbg_first = 1;      /* no message yet */

#if OSDBOOT_DEBUG
/* The last lines of the log, for the boot screen. Its last column and
   row fall past the edge of the display, so the log leaves them out. */
#define DBG_LOG_ROWS    32
#define DBG_LOG_COLS    57      /* the boot screen's 58 but the last */
#define DBG_LOG_ATTR    ATTR(UI_WHITE, UI_BLACK)

static char dbg_log[DBG_LOG_ROWS][DBG_LOG_COLS];
static int dbg_log_row;         /* the line being written, counted from the first */
static int dbg_log_col;
static struct screen *dbg_scr;  /* the boot screen, once it is up */
static int dbg_drawing;

static void dbg_log_puts(const unsigned char *s);
static void dbg_log_draw(void);
#endif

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
#if OSDBOOT_DEBUG
	if (dbg_flags & DBG_SCREEN) {
		dbg_log_puts(buf);
		dbg_log_draw();
	}
#endif
	return 0;
}

#if OSDBOOT_DEBUG
/* Fills the screen with color while the boot screen is not up. */
void dbg_color(int color)
{
	if (dbg_scr == NULL) {
		gs_fill(color);
	}
}

/* Shows the log on scr from now on, the lines written so far first. */
void dbg_attach(struct screen *scr)
{
	dbg_scr = scr;
	dbg_log_draw();
}

/* Stops for good, leaving the log, or the color of an error, on the screen. */
void dbg_halt(void)
{
	dbg_printf("stopped\n");
	dbg_color(DBG_COLOR_HALT);
	for (;;) {
		SleepThread();
	}
}

/* Starts a line of the log. */
static void dbg_log_newline(void)
{
	dbg_log_row++;
	dbg_log_col = 0;
	memset(dbg_log[dbg_log_row % DBG_LOG_ROWS], 0, DBG_LOG_COLS);
}

/* Adds s to the log. A long line goes on in the next ones, after the
   width of the time stamp. '@' is the logo in the font, three rows high:
   it becomes '?'. */
static void dbg_log_puts(const unsigned char *s)
{
	for (; *s != '\0'; s++) {
		if (*s == '\n') {
			dbg_log_newline();
			continue;
		}
		if (*s < ' ') {
			continue;
		}
		if (dbg_log_col == DBG_LOG_COLS) {
			dbg_log_newline();
			memset(dbg_log[dbg_log_row % DBG_LOG_ROWS], ' ', DBG_STAMP_LEN);
			dbg_log_col = DBG_STAMP_LEN;
		}
		dbg_log[dbg_log_row % DBG_LOG_ROWS][dbg_log_col++] = *s == '@' ? '?' : *s;
	}
}

/* Draws the last lines of the log over the whole boot screen, and waits
   for the GS to take them. A message written while drawing is shown by
   the next one. */
static void dbg_log_draw(void)
{
	struct cell c;
	const char *line;
	int rows, first, last, x, y;

	if (dbg_scr == NULL || dbg_drawing) {
		return;
	}
	dbg_drawing = 1;
	rows = dbg_scr->r.h - 1 < DBG_LOG_ROWS ? dbg_scr->r.h - 1 : DBG_LOG_ROWS;
	last = dbg_log_col > 0 ? dbg_log_row : dbg_log_row - 1; /* the empty line after a '\n' is not shown */
	first = last - rows + 1;
	if (first < 0) {
		first = 0;
	}
	CELL_SET_ATTR(c, DBG_LOG_ATTR);
	for (y = 0; y < dbg_scr->r.h; y++) {
		line = y < rows && first + y <= last ? dbg_log[(first + y) % DBG_LOG_ROWS] : NULL;
		for (x = 0; x < dbg_scr->r.w; x++) {
			if (line != NULL && x < DBG_LOG_COLS && line[x] != '\0') {
				c.ch = (unsigned char)line[x];
			} else {
				c.ch = ' ';
			}
			dbg_scr->cells[y * dbg_scr->r.w + x] = c;
		}
	}
	gs_draw_screen(dbg_scr->cells);
	sceGsSyncPath(0, 0);
	dbg_drawing = 0;
}
#endif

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
