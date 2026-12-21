/* Two reads of CDVDMAN 2.27 for CDVDFSV, one N-command each: sceCdRead0 in
 * the sector size of mode, sceCdRV of raw DVD sectors, 2064 bytes with their
 * IDs. In CDVDMAN 2.32 both take two more arguments. */
#ifndef IOP_CDVDMAN_227_H
#define IOP_CDVDMAN_227_H

#include <cdvdman.h>

int sceCdRead0(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode);
int sceCdRV(u_int lsn, u_int sectors, void *buf, sceCdRMode *mode);

#endif /* IOP_CDVDMAN_227_H */
