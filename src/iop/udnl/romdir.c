/* UDNL: the ROMDIR images, their files and the extended information of the files. */

#include <types.h>
#include "udnl.h"

/*
 * Looks for the ROMDIR of an image from start to end: the entry of its RESET
 * file, whose padded size is the distance from start to the entry. The entry after
 * it is the ROMDIR's own, whose size gives where the extended information starts.
 */
struct RomImgData *GetIOPRPStat(void *start, void *end, struct RomImgData *rid)
{
	struct romdir_entry *p;
	u_int offset;

	for (p = start, offset = 0; (void *)p < end; p++, offset += sizeof(*p)) {
		if (ROMDIR_IS_RESET(p, offset)) {
			rid->ImageStart = start;
			rid->RomdirStart = p;
			rid->RomdirEnd = (char *)p + p[1].size;
			return rid;
		}
	}
	rid->ImageStart = NULL;
	return NULL;
}

/* Looks for the file name, up to the first blank, in an image. */
struct RomdirFileStat *GetFileStatFromImage(struct RomImgData *rid, const char *filename, struct RomdirFileStat *stat)
{
	struct romdir_entry *p;
	u_int offset, extoffset;
	u_int name[ROM_NAME_BUF / sizeof(u_int)];   /* only the first ten bytes are compared */
	int i;

	offset = 0;
	extoffset = 0;
	p = rid->RomdirStart;
	name[2] = 0;
	name[1] = 0;
	name[0] = 0;
	for (i = 0; i < ROM_NAME_BUF && *filename > ' '; i++)
		((char *)name)[i] = *filename++;
	while (((u_int *)p->name)[0] != 0) {
		if (ROMDIR_NAME_EQ(p, name)) {
			stat->romdirent = p;
			stat->data = (char *)rid->ImageStart + offset;
			stat->extinfo = NULL;
			if (p->extinfo_size)
				stat->extinfo = (char *)rid->RomdirEnd + extoffset;
			return stat;
		}
		offset += ROMDIR_ALIGN(p->size);
		extoffset += p->extinfo_size;
		p++;
	}
	return NULL;
}

/* Returns the field of the extended information of a file of the type given, or NULL. */
u_int *GetFileInfo(struct RomdirFileStat *stat, int type)
{
	u_int *p = stat->extinfo;
	u_int *end = p + stat->romdirent->extinfo_size / sizeof(u_int);

	for (; p < end; p += 1 + EXTINFO_LEN(*p) / sizeof(u_int)) {
		if (EXTINFO_TYPE(*p) == type)
			return p;
	}
	return NULL;
}
