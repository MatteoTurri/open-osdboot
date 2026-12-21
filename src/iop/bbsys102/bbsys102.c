/* Reserve the authentication image and leave its encrypted location for the EE. */

#include <kernel.h>
#include <sysmem.h>
#include <auth_image.h>
#include <des_blocks.h>
#include "../bbsys/random.h"

int start(int argc, char *argv[])
{
	u_char *image;
	u_int *location;
	u_char key[] = AUTH_OFFSET_KEY;
	u_char offset_key[DES_KEY_SIZE];

	if (rnd_init() < 0) /* redundant as written */
		goto done;

	location = (u_int *)AUTH_OFFSET_ADDR;
	RAND_FILL(location, (int)sizeof(*location));
	/* The low bit selects ALLOC_FIRST or ALLOC_LAST. */
	image = AllocSysMemory(*location & 1, AUTH_IMAGE_SIZE, NULL);
	if (image == NULL)
		goto done;

	/* The EE recovers the offset by XORing the two words after decryption. */
	location++;
	*location = (u_int)image ^ location[-1];
	location--;
	des_ecb_enc(key, key + DES_KEY_SIZE, offset_key, 1);
	des_ecb_enc((u_char *)location, offset_key, (u_char *)location, 1);
	if (key_header_make(image, AUTH_HEAD_SIZE, AUTH_HEAD_SIZE) < 0)
		goto done; /* redundant as written */

done:
	/* Clear the local pointers and overwrite both keys. */
	image = NULL; /* redundant as written */
	location = NULL; /* redundant as written */
	RAND_FILL(key, 2 * DES_KEY_SIZE);
	RAND_FILL(offset_key, DES_KEY_SIZE);
	return NO_RESIDENT_END;
}
