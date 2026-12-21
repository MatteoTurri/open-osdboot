/* MODLOAD: a file of the ROMDIR image of the boot ROM. */

#include <types.h>
#include <romdir.h>
#include "mlpriv.h"

/*
 * Looks for the ROMDIR of an image from start to end, the entry of its RESET
 * file, whose padded size is the distance from start to the entry. Looks for the file
 * name in that directory and returns the address of the file, or NULL.
 */
void *SearchRomFile(void *start, void *end, u_int *name)
{
	struct romdir_entry *p;
	u_int offset;

	for (p = start, offset = 0; (void *)p < end; p++, offset += sizeof(*p)) {
		if (ROMDIR_IS_RESET(p, offset)) {
			for (offset = 0; ((u_int *)p->name)[0] != 0; p++) {
				if (ROMDIR_NAME_EQ(p, name))
					return (char *)start + offset;
				offset += ROMDIR_ALIGN(p->size);
			}
		}
	}
	return NULL;
}
