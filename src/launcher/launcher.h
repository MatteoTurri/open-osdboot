#ifndef LAUNCHER_H
#define LAUNCHER_H

/*
 * What the parts of the launcher share: the unpacker of the ROM's OSDSYS and
 * the argument vector of the LoadExecPS2 routines copied into OSDSYS.
 */

#include <eetypes.h>

#define LOADEXEC_MAXARGS 16

#define SYS_LOADEXECPS2  6

/* the argument vector follows the copy of the routine in OSDSYS */
extern char *loadexec_args[LOADEXEC_MAXARGS];

void osd100_loadexec(char *filename, int argc, char *argv[]);
void osd101_loadexec(char *filename, int argc, char *argv[]);

void unpack_init(u_char *src);
void unpack_getflags(void);
void unpack_decode(u_char *dst);
int unpack(u_char *src, u_char *dst);
int unpack_size(u_char *src);

void clear_memory(u_long128 *start, u_long128 *end);

#endif /* LAUNCHER_H */
