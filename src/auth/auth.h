#ifndef AUTH_H
#define AUTH_H

/*
 * Boot authentication and installation of the image in IOP memory.
 */

#include <eetypes.h>

int sys1_bind(void);

int auth_image_build(u_char *buf, u_int size, u_int len);
int auth_image_install(u_char *buf, u_int size);

#endif /* AUTH_H */
