/* What the parts of the ATA driver share: the ATA interface and the functions of each part. */

#ifndef ATADPRIV_H
#define ATADPRIV_H

#include <types.h>
#include "atahw.h"

/* atamode.c */
void ata_set_dir(int dir);
void ata_pio_mode(int mode);
void ata_multiword_dma_mode(int mode);
void ata_ultra_dma_mode(int mode);

/* atadebug.c */
void ata_print_ident_string(u_short *data, int len);
void ata_get_ident_string(char *buf, u_short *data, int len);

/*
 * A debug build (make DEBUG=1) sends the messages to the log osdboot shows
 * (Dev9Log), with more of them: DPRINTF. Elsewhere DPRINTF leaves nothing,
 * not even an empty block, so that the code is the same as without it.
 */
#include "debug_build.h"
#if OSDBOOT_DEBUG
#include <dev9.h>
#define printf          Dev9Log
#define DPRINTF(args)   Dev9Log args
#else
#define DPRINTF(args)
#endif

#endif /* ATADPRIV_H */
