/*
 * The messages of DEV9, ATAD and HDD. A debug build (make DEBUG=1) sends them
 * to the log osdboot shows (Dev9Log), with more of them: DPRINTF. Elsewhere
 * DPRINTF leaves nothing, not even an empty block, so that the code is the
 * same as without it. To include after <stdio.h>, as it replaces printf.
 */

#ifndef IOP_DEV9LOG_H
#define IOP_DEV9LOG_H

#include "debug_build.h"

#if OSDBOOT_DEBUG
/* a printf whose output osdboot also shows, exported by DEV9 */
int Dev9Log(const char *fmt, ...);

#define printf          Dev9Log
#define DPRINTF(args)   Dev9Log args
#else
#define DPRINTF(args)
#endif

#endif /* IOP_DEV9LOG_H */
