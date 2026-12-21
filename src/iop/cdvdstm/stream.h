/* Each stream alternates between a producer in the drive interrupt and
 * a reader of the filled banks. Bank offsets and transfer sizes are bytes.
 */
#ifndef CDVDSTM_STREAM_H
#define CDVDSTM_STREAM_H

#include <kernel.h>
#include <cdvdstm.h>
#include <cdvdstream.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>

extern int stream_verbose;

#define VERBOSE_PRINTF(level, args)     if (stream_verbose >= (level)) printf args
#define VERBOSE_KPRINTF(level, args)    if (stream_verbose >= (level)) Kprintf args
#define TRACE(args)                     VERBOSE_KPRINTF(1, args)
#define BANK_STATUS full[0], full[1], full[2], full[3], full[4], write_bank, read_bank
#define TRACE_OVERRUN() TRACE(("CD read buffer over run %d %d %d %d %d gp %d pp %d\n", BANK_STATUS))

void ee_stream(cdstm_devctl *req, int arglen, void *out);

#endif /* CDVDSTM_STREAM_H */
