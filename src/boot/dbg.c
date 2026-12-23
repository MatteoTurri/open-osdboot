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
/* The lines of the log, for the boot screen, which shows the last ones and
   all of them a page at a time. Its last column and row fall past the edge
   of the display, so the log leaves them out. */
#define DBG_LOG_ROWS    32
#define DBG_LOG_COLS    57      /* the boot screen's 58 but the last */
#define DBG_LOG_LINES   256     /* the lines kept */
#define DBG_LOG_ATTR    ATTR(UI_WHITE, UI_BLACK)

static char dbg_log[DBG_LOG_LINES][DBG_LOG_COLS];
static int dbg_log_row;         /* the line being written, counted from the first */
static int dbg_log_col;
static struct screen *dbg_scr;  /* the boot screen, once it is up */
static int dbg_drawing;
static int dbg_paging;          /* the pages are on the screen: new lines wait */

static void dbg_output(const unsigned char *buf);
static void dbg_log_puts(const unsigned char *s);
static void dbg_log_draw(void);
static void dbg_log_draw_lines(const char *head, int first, int last);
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
#if OSDBOOT_DEBUG
	dbg_output(buf);
#else
	if (dbg_flags & DBG_CONSOLE) {
		printf("%s", buf);
	}
	if (dbg_flags & DBG_SIO) {
		sio_puts(buf);
	}
#endif
	return 0;
}

#if OSDBOOT_DEBUG
static void dbg_output(const unsigned char *buf)
{
	if (dbg_flags & DBG_CONSOLE) {
		printf("%s", buf);
	}
	if (dbg_flags & DBG_SIO) {
		sio_puts(buf);
	}
	if (dbg_flags & DBG_SCREEN) {
		dbg_log_puts(buf);
		dbg_log_draw();
	}
}

/* Writes a line that carries its own time stamp, from another clock: the
   IOP's (src/boot/ioplog.c). */
void dbg_put_line(const char *line)
{
	unsigned char buf[DBG_BUF_SIZE];

	if (!dbg_newline) {
		dbg_printf("\n");
	}
	sprintf(buf, "%.*s\n", DBG_BUF_SIZE - 2, line);
	dbg_output(buf);
}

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

/* Stops for good, leaving the log, or the color of an error, on the
   screen: its last lines, then the whole log a page at a time, over and
   over. */
void dbg_halt(void)
{
	int i;

	dbg_printf("stopped\n");
	dbg_color(DBG_COLOR_HALT);
	if (dbg_scr != NULL) {
		for (;;) {
			for (i = 0; i < DBG_HALT_LAST_SECS * VBL_PER_SEC; i++) {
				vbl_wait();
			}
			dbg_pages(DBG_HALT_PAGE_SECS);
		}
	}
	for (;;) {
		SleepThread();
	}
}

/* Shows the whole log a page at a time, each for secs seconds, then its
   last lines again. */
void dbg_pages(int secs)
{
	char head[DBG_LOG_COLS + 1];
	int rows, first, last, npages, page, line, i;

	if (dbg_scr == NULL) {
		return;
	}
	rows = (dbg_scr->r.h - 1 < DBG_LOG_ROWS ? dbg_scr->r.h - 1 : DBG_LOG_ROWS) - 1; /* below the heading */
	last = dbg_log_col > 0 ? dbg_log_row : dbg_log_row - 1;
	first = dbg_log_row - DBG_LOG_LINES + 1; /* the oldest line the current one has not replaced */
	if (first < 0) {
		first = 0;
	}
	npages = (last - first + rows) / rows;
	dbg_paging = 1;
	for (page = 0; page < npages; page++) {
		line = first + page * rows;
		sprintf(head, "--- log page %d of %d, lines %d-%d ---", page + 1, npages, line + 1,
		    line + rows - 1 < last ? line + rows : last + 1);
		dbg_log_draw_lines(head, line, line + rows - 1 < last ? line + rows - 1 : last);
		for (i = 0; i < secs * VBL_PER_SEC; i++) {
			vbl_wait();
		}
	}
	dbg_paging = 0;
	dbg_log_draw();
}

/* Starts a line of the log. */
static void dbg_log_newline(void)
{
	dbg_log_row++;
	dbg_log_col = 0;
	memset(dbg_log[dbg_log_row % DBG_LOG_LINES], 0, DBG_LOG_COLS);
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
			memset(dbg_log[dbg_log_row % DBG_LOG_LINES], ' ', DBG_STAMP_LEN);
			dbg_log_col = DBG_STAMP_LEN;
		}
		dbg_log[dbg_log_row % DBG_LOG_LINES][dbg_log_col++] = *s == '@' ? '?' : *s;
	}
}

/* Draws the last lines of the log over the whole boot screen. A message
   written while drawing, or while the pages are up, is shown by the next
   one. */
static void dbg_log_draw(void)
{
	int rows, first, last;

	if (dbg_scr == NULL || dbg_paging) {
		return;
	}
	rows = dbg_scr->r.h - 1 < DBG_LOG_ROWS ? dbg_scr->r.h - 1 : DBG_LOG_ROWS;
	last = dbg_log_col > 0 ? dbg_log_row : dbg_log_row - 1; /* the empty line after a '\n' is not shown */
	first = last - rows + 1;
	if (first < 0) {
		first = 0;
	}
	dbg_log_draw_lines(NULL, first, last);
}

/* Draws head, if given, then the lines of the log from first to last, over
   the whole boot screen, and waits for the GS to take them. */
static void dbg_log_draw_lines(const char *head, int first, int last)
{
	struct cell c;
	const char *line;
	int rows, skip, n, x, y;

	if (dbg_scr == NULL || dbg_drawing) {
		return;
	}
	dbg_drawing = 1;
	rows = dbg_scr->r.h - 1 < DBG_LOG_ROWS ? dbg_scr->r.h - 1 : DBG_LOG_ROWS;
	skip = head != NULL ? 1 : 0;    /* the rows above the lines */
	CELL_SET_ATTR(c, DBG_LOG_ATTR);
	for (y = 0; y < dbg_scr->r.h; y++) {
		n = first + y - skip;
		if (y < skip) {
			line = head;
		} else if (y < rows && n <= last) {
			line = dbg_log[n % DBG_LOG_LINES];
		} else {
			line = NULL;
		}
		for (x = 0; x < dbg_scr->r.w; x++) {
			if (line != NULL && (x == DBG_LOG_COLS || line[x] == '\0')) {
				line = NULL;    /* the rest of the row is blank */
			}
			if (line != NULL) {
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
