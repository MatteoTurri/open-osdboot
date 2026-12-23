/*
 * The log of the IOP drivers in a debug build: DEV9 keeps it, ATAD and HDD
 * write to it through DEV9 (Dev9Log), and osdboot shows it with its own.
 * osdboot finds it in IOP memory by its two magic words, which DEV9 writes
 * at run time: they are found nowhere else, not even in DEV9's own image.
 */

#ifndef IOPLOG_H
#define IOPLOG_H

#define IOPLOG_MAGIC0   0x4c504f49      /* "IOPL" */
#define IOPLOG_MAGIC1   0x3a474f4c      /* "LOG:" */
#define IOPLOG_SIZE     6144            /* bytes of text */

struct ioplog {
	unsigned int magic[2];
	unsigned int len;                   /* the bytes of text written, set after them */
	unsigned int lost;                  /* the bytes that did not fit */
	char text[IOPLOG_SIZE];             /* lines, each after the IOP time */
};

#endif /* IOPLOG_H */
