#ifndef RELOC_H
#define RELOC_H

/*
 * Relocatable images: the relocations of an image and where it starts.
 */

/* One relocation; a type of 0 ends the table. */
struct reloc {
	unsigned int offset;        /* in the image */
	int type;                   /* R_MIPS_* */
};

struct reloc_info {
	struct reloc *relocs;
	int nrelocs;
	void *image;
	int size;
	void *entry;                /* the image starts there */
};

int reloc_relocate(struct reloc_info *info, unsigned int addr);
int reloc_apply(void *image, unsigned int addr, struct reloc *r);
int reloc_init(struct reloc_info *info, void *buf, int size);

#endif /* RELOC_H */
