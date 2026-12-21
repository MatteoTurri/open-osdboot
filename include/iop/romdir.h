/* The ROMDIR image of the boot ROM and of the reset images: its files and their entries. */

#ifndef IOP_ROMDIR_H
#define IOP_ROMDIR_H

#include <types.h>

#define BOOT_ROM_START      0xbfc00000
#define BOOT_ROM_SCAN_LIMIT (BOOT_ROM_START + 0x10000) /* search the first 64 KB for ROMDIR */

/* the file an image starts with, whose ROMDIR entry is the first one */
#define ROMDIR_RESET_0      0x45534552  /* "RESE" */
#define ROMDIR_RESET_1      0x54        /* "T" */

#define ROMDIR_ALIGN(n)     (((n) + 15) & ~15)  /* each file starts on 16 bytes */

/* Names occupy ten bytes on disk and three words in a lookup buffer. */
#define ROM_NAME_LEN        10
#define ROM_NAME_BUF        ((ROM_NAME_LEN + 3) & ~3)

/* File data and EXTINFO records both follow directory order. Only file data is padded to 16 bytes. */
struct romdir_entry {
	char name[ROM_NAME_LEN];
	short extinfo_size;     /* the bytes of its EXTINFO records */
	u_int size;
};

/* The first entry describes RESET, whose padded data ends where ROMDIR starts. */
#define ROMDIR_IS_RESET(p, offset) \
	(((u_int *)(p)->name)[0] == ROMDIR_RESET_0 && ((u_int *)(p)->name)[1] == ROMDIR_RESET_1 \
	 && *(short *)&(p)->name[8] == 0 && ROMDIR_ALIGN((p)->size) == (offset))

/* Compare only the ten bytes stored in the entry. */
#define ROMDIR_NAME_EQ(p, words) \
	(((u_int *)(p)->name)[0] == (words)[0] && ((u_int *)(p)->name)[1] == (words)[1] \
	 && *(short *)&(p)->name[8] == *(short *)&(words)[2])

/* a word of an EXTINFO record: the value (16 bits), the length of the data after it (8), the type (8) */
#define EXTINFO_VALUE(w)    ((w) & 0xffff)
#define EXTINFO_LEN(w)      (((w) >> 16) & 0xff)
#define EXTINFO_TYPE(w)     ((w) >> 24)
/* the types of a record */
#define EXTINFO_DATE        1
#define EXTINFO_VERSION     2
#define EXTINFO_COMMENT     3

#endif /* IOP_ROMDIR_H */
