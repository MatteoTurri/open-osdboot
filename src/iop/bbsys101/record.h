/* The Sys1 reply built from the drive identification sector. */

#ifndef BBSYS101_RECORD_H
#define BBSYS101_RECORD_H

#include <types.h>

void sys1_make_record(u_char *record, const u_char *id);

#endif /* BBSYS101_RECORD_H */
