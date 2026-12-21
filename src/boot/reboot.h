#ifndef REBOOT_H
#define REBOOT_H

/*
 * The reboot of the IOP with a module image held in EE memory.
 */

#include <eetypes.h>

int iop_reboot(void *image, int size, int arglen, const char *args);

void iop_find_modload(u_int *load_buffer, u_int *start_module);
void iop_find_loadfile(u_int *check, u_int *entry);

#endif /* REBOOT_H */
