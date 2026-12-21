/*
 * UDNL: what its files share. The loader has its own copy of LOADCORE's code
 * that loads an executable, of a release whose module record keeps the id of
 * the module in a halfword.
 */

#ifndef UDNL_UDNL_H
#define UDNL_UDNL_H

#include <types.h>
#include <execfmt.h>
#include <romdir.h>
#include <iopboot.h>
#include <module.h>

/* a module in memory: this record sits in the MODINFO_SIZE bytes before its text */
typedef struct _ModuleInfo_t {
	struct _ModuleInfo_t *next;
	const char *name;
	u_short version;
	u_short flags;
	u_short id;
	u_int entry;
	u_int gp;
	u_int text_start;
	u_int text_size;
	u_int data_size;
	u_int bss_size;
	u_int unused1; /* unused, but part of the layout */
	u_int unused2; /* unused, but part of the layout */
} ModuleInfo_t;

/* execobj.c */
int ProbeExecutableObject(void *image, FileInfo_t *fi);
int LoadExecutableObject(void *image, FileInfo_t *fi);
void CopyModInfo(FileInfo_t *fi, ModuleInfo_t *mi);

/* LOADCORE's cache.s */
void FlushIcache(void);

/* a ROMDIR image in memory */
struct RomImgData {
	void *ImageStart;
	struct romdir_entry *RomdirStart;
	void *RomdirEnd;                /* the extended information of the files */
};

/* a file of a ROMDIR image */
struct RomdirFileStat {
	struct romdir_entry *romdirent;
	void *data;
	void *extinfo;                  /* NULL if it has none */
};

/* romdir.c */
struct RomImgData *GetIOPRPStat(void *start, void *end, struct RomImgData *rid);
struct RomdirFileStat *GetFileStatFromImage(struct RomImgData *rid, const char *filename, struct RomdirFileStat *stat);
u_int *GetFileInfo(struct RomdirFileStat *stat, int type);

/* unpack.c */
int UnpackImage(void *packed, void *buf);
int UnpackedSize(void *packed);

#endif /* UDNL_UDNL_H */
