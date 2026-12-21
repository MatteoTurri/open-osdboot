#ifndef DBG_H
#define DBG_H

/*
 * Debug messages, to the console and to the SIO serial port.
 */

#define DBG_BUF_SIZE    1024

/* dbg_flags: where dbg_printf writes */
#define DBG_SIO         0x2
#define DBG_CONSOLE     0x4
/* other flag bits, never tested */
#define DBG_FLAG_01     0x1
#define DBG_FLAG_08     0x8

extern int dbg_flags;

int dbg_clrflags(int flags);
int dbg_printf(const char *fmt, ...);
int sio_getc(void);
int sio_putc(char c);
void sio_puts(const char *s);

#endif /* DBG_H */
