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

#include <dev9log.h>        /* last: it replaces printf in a debug build */

#endif /* ATADPRIV_H */
