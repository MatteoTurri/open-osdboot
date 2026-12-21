/* secrman: the authentication of memory cards. */

#ifndef IOP_SECRMAN_H
#define IOP_SECRMAN_H

#include <types.h>
#include <sio2man.h>

/* the transfers of the authentication go through the card driver */
typedef int (*McCommandHandler_t)(int port, int slot, sio2_transfer_data_t *sio2data);
typedef int (*McDevIDHandler_t)(int port, int slot);

void SecrSetMcCommandHandler(McCommandHandler_t handler);
void SecrSetMcDevIDHandler(McDevIDHandler_t handler);
/* nonzero when the card of the slot is authenticated */
int SecrAuthCard(int port, int slot, int cnum);

#endif /* IOP_SECRMAN_H */
