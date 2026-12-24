#ifndef DBG_H
#define DBG_H

/*
 * Debug messages, to the console and to the SIO serial port, and in a debug
 * build (make DEBUG=1) to the screen.
 */

#include "debug_build.h"        /* OSDBOOT_DEBUG, written by make */

#define DBG_BUF_SIZE    1024

/* dbg_flags: where dbg_printf writes */
#define DBG_SIO         0x2
#define DBG_CONSOLE     0x4
#define DBG_SCREEN      0x10    /* the log on the boot screen, in a debug build */
/* other flag bits, never tested */
#define DBG_FLAG_01     0x1
#define DBG_FLAG_08     0x8

#if OSDBOOT_DEBUG
/* the files whose messages a debug build shows */
#define MAIN_DEBUG
#define BOOT_DEBUG
#define LD_DEBUG
#define MODULE_DEBUG
#define RELOC_DEBUG
#define DEV9_DEBUG

/* The color of the whole screen at each step before the boot screen
   shows the log, 0xBBGGRR: a hang leaves the color of its step. */
#define DBG_COLOR_WRAPPER       0xff00ff        /* magenta: the wrapper decrypts osdboot */
#define DBG_COLOR_MAIN          0xff0000        /* blue: osdboot runs */
#define DBG_COLOR_IOP           0x00ffff        /* yellow: the IOP is reset */
#define DBG_COLOR_IOP_UP        0x00ff00        /* green: the IOP is back, the boot screen comes next */
#define DBG_COLOR_HALT          0x0000ff        /* red: stopped by an error */
#endif

struct screen;

extern int dbg_flags;

int dbg_clrflags(int flags);
int dbg_printf(const char *fmt, ...);
int sio_getc(void);
int sio_putc(char c);
void sio_puts(const char *s);

#if OSDBOOT_DEBUG
/* how long each page of the log stays up: when stopped, and before the kernel starts */
#define DBG_HALT_LAST_SECS      20      /* the last lines, between the rounds of pages */
#define DBG_HALT_PAGE_SECS      10
#define DBG_BOOT_PAGE_SECS      6

void dbg_color(int color);
void dbg_attach(struct screen *scr);
void dbg_halt(void);
void dbg_pages(int secs);
void dbg_put_line(const char *line);

/* ioplog.c: the log of the IOP drivers */
void ioplog_clear(void);
void ioplog_show(void);
#else
#define dbg_color(color)        ((void)0)
#define dbg_attach(scr)         ((void)0)
#define dbg_pages(secs)         ((void)0)
#define ioplog_clear()          ((void)0)
#define ioplog_show()           ((void)0)
#endif

#endif /* DBG_H */
