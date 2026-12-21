/*
 * Relocatable images: a header locates a table of MIPS relocations and the
 * image they apply to, so the image can run wherever it is copied.
 */

#include <string.h>
#include "dbg.h"
#include "reloc.h"

#ifdef RELOC_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define R_MIPS_32       2
#define R_MIPS_26       4
#define R_MIPS_HI16     5
#define R_MIPS_LO16     6

int reloc_relocate(struct reloc_info *info, unsigned int addr)
{
	return reloc_apply(info->image, addr, info->relocs);
}

/* Pairs each HI16 with the next LO16, whose immediate is sign-extended. */
int reloc_apply(void *image, unsigned int addr, struct reloc *r)
{
	unsigned int *p;
	unsigned int *hi;
	unsigned int v;
	int i;

	hi = NULL;
	for (i = 0; r[i].type != 0; i++) {
		p = (unsigned int *)((char *)image + r[i].offset);
		switch (r[i].type) {
		case R_MIPS_32:
			*p += addr;
			break;
		case R_MIPS_26:
			*p += (addr >> 2) & 0x3ffffff;
			break;
		case R_MIPS_HI16:
			hi = p;
			break;
		case R_MIPS_LO16:
			if (hi == NULL) {
				return 1;
			}
			v = (*hi << 16) + *(short *)p + addr;
			if (v & 0x8000) {
				v += 0x10000;
			}
			*hi = (*hi & 0xffff0000) | (v >> 16);
			hi = NULL;
			*p = (*p & 0xffff0000) | (v & 0xffff);
			break;
		default:
			return 1;
		}
	}
	return hi != NULL;
}

/* Byte offsets from the start of the file, sizes in bytes. */
struct reloc_header {
	int header_size;
	int relocs_offset;
	int nrelocs;
	int image_offset;
	int image_size;
};

int reloc_init(struct reloc_info *info, void *buf, int size)
{
	struct reloc_header *hp = buf;
	struct reloc_header h;

	if (size < sizeof(hp->header_size)) {
		return -1;
	}
	memset(&h, 0, sizeof(h));
	if (size < hp->header_size) {
		return -1;
	}
	memcpy(&h, buf, hp->header_size > sizeof(h) ? sizeof(h) : hp->header_size);
	if (h.relocs_offset <= 0 || h.image_offset <= 0 || h.nrelocs <= 0 || h.image_size <= 0) {
		return -1;
	}
	if (size < h.relocs_offset + h.nrelocs * sizeof(struct reloc) || size < h.image_offset + h.image_size) {
		return -1;
	}
	info->relocs = (struct reloc *)((char *)buf + h.relocs_offset);
	info->nrelocs = h.nrelocs;
	info->image = (char *)buf + h.image_offset;
	info->size = h.image_size;
	info->entry = (char *)buf + h.image_offset;
	DPRINTF(("reloc_init: %d relocs, image at %x, %d bytes\n", info->nrelocs, info->image, info->size));
	return 0;
}
