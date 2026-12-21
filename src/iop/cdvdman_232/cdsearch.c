/* CDVDMAN: ISO 9660 lookup caches the first sector of the path table
 * and the first sector of the most recently searched directory. */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include <sysclib.h>
#include <errno.h>
#include "cdvdman.h"

extern cdvdman_internal cdvdman_istruct;

/* a record of the path table */
typedef struct {
	u_char name_len;
	u_char ext_attr_len;
	u_char extent[4];       /* the first sector of the directory */
	u_char parent[2];       /* the number of the parent, from 1 */
	char name[1];           /* name_len bytes, padded to an even length */
} iso9660_path;

/* a record of a directory */
typedef struct {
	u_char length;
	u_char ext_attr_length;
	u_char extent[8];       /* little-endian, then big-endian */
	u_char size[8];
	u_char date[7];         /* years from 1900, month, day, hour, minute, second, zone */
	u_char flags;
	u_char file_unit_size;
	u_char interleave;
	u_char volume_sequence_number[4];
	u_char name_len;
	char name[1];
} iso9660_dirent;

/* the primary volume descriptor, at sector 16 */
#define PVD_ID              1       /* "CD001" */
#define PVD_PATH_TABLE_L    0x8c    /* the first sector of the little-endian path table */

/* where the path table of a DVD is */
#define DVD_PATH_TABLE      257

#define ISO_MAX_DEPTH       8
#define ISO_NAME_BYTES      32
#define ISO_COMPARE_BYTES   12      /* compare at most the first 12 bytes */
#define ISO_MAX_FILES       64
#define ISO_MAX_DIRS        128

/* a directory of the path table */
typedef struct {
	int number;
	int parent;             /* 0 after the last directory */
	int extent;
	char name[ISO_NAME_BYTES];
} cdsearch_dir;

int cdvdman_verbose = 0;
static int cdvdman_fs_cdsec = 0;    /* the directory in cdvdman_filetbl, 0 for none */
static int cdvdman_fs_layer = -1;   /* the layer of cdvdman_dirtbl */
static int cdvdman_fs_cache = 0;    /* the tables are valid for the disc */
static int cdvdman_fs_base2 = 0;    /* the first sector of the layer */

static sceCdlFILE cdvdman_filetbl[ISO_MAX_FILES];  /* empty name terminates a partial table */
static cdsearch_dir cdvdman_dirtbl[ISO_MAX_DIRS];
static char cdvdman_fs_rbuf[CD_SECTOR_BYTES];

static int cdvdman_cmpname(const char *p, const char *q);
static int CD_newmedia(int layer);
static int cdvdman_finddir(int parent, const char *name);
static int CD_cachefile(int dsec, int layer);
static int disc_read(int size, int loc, void *buffer, int layer);

/*
 * Finds the file of the path name ("\DIR\FILE;1", at most 8 levels) on
 * a layer of the disc. 1 if found, with its entry in fp.
 */
int CdSearchFileInner(sceCdlFILE *fp, const char *name, int layer)
{
	int parent_level;
	int i;
	char *q;
	const char *p;
	char name_buf[ISO_NAME_BYTES];

	VERBOSE_PRINTF(1, ("CdSearchFile: start name= %s layer= %d\n", name, layer));
	if (cdvdman_fs_layer != layer)
		cdvdman_fs_cache = 0;
	if (cdvdman_mediactl(MEDIA_SEARCH) || !cdvdman_fs_cache) {
		VERBOSE_PRINTF(1, ("CdSearchFile Topen= %s\n", name));
		if (!CD_newmedia(layer)) {
			cdvdman_fs_cache = 0;
			return 0;
		}
		cdvdman_fs_cache = 1;
	} else {
		VERBOSE_KPRINTF(1, ("CdSearchFile: cache dir data used\n"));
	}
	VERBOSE_PRINTF(1, ("CdSearchFile Topen end\n"));
	if (*name != '\\')
		return 0;
	/* each level ends in a backslash; the root has an empty name, the file the rest */
	name_buf[0] = '\0';
	parent_level = 1;
	p = name;
	for (i = 0; i < ISO_MAX_DEPTH; i++) {
		for (q = name_buf; *p != '\\' && *p != '\0';)
			*q++ = *p++; /* NOTE: bug: a long path component overruns name_buf */
		if (*p == '\0')
			break;
		p++;
		*q = '\0';
		parent_level = cdvdman_finddir(parent_level, name_buf);
		if (parent_level == -1) {
			name_buf[0] = '\0';
			break;
		}
	}
	if (i >= ISO_MAX_DEPTH) {
		VERBOSE_PRINTF(1, ("%s: path level (%d) error\n", name, i));
		return 0;
	}
	if (name_buf[0] == '\0') {
		VERBOSE_PRINTF(1, ("%s: dir was not found\n", name));
		return 0;
	}
	*q = '\0';
	if (!CD_cachefile(parent_level, layer)) {
		VERBOSE_PRINTF(1, ("CdSearchFile: disc error\n"));
		return 0;
	}
	VERBOSE_PRINTF(2, ("CdSearchFile: searching %s...\n", name_buf));
	for (i = 0; i < ISO_MAX_FILES && cdvdman_filetbl[i].name[0] != '\0'; i++) {
		VERBOSE_PRINTF(1, ("%d %s %s\n", i, cdvdman_filetbl[i].name, name_buf));
		if (cdvdman_cmpname(cdvdman_filetbl[i].name, name_buf)) {
			VERBOSE_PRINTF(2, ("%s:  found\n", name_buf));
			memcpy(fp, &cdvdman_filetbl[i], sizeof(sceCdlFILE));
			if (layer)
				fp->lsn += cdvdman_fs_base2;
			return 1;
		}
	}
	VERBOSE_PRINTF(1, ("%s: not found\n", name_buf));
	return 0;
}

/* the directory of the path dirname, its number in the path table */
int sceCdSearchDir(char *dirname, int layer)
{
	sceCdlFILE fp;

	VERBOSE_PRINTF(1, ("_sceCdSearchDir: dir name %s layer %d\n", dirname, layer));
	if (!sceCdLayerSearchFile(&fp, dirname, layer))
		return -ENOENT;
	return cdvdman_fs_cdsec;
}

/* the entry index of the directory dsec into fp: 1, 0 after the last */
int sceCdReadDir(sceCdlFILE *fp, int dsec, int index, int layer)
{
	VERBOSE_PRINTF(1, ("_sceCdReadDir: current= %d dsec= %d layer= %d\n", cdvdman_fs_cdsec, dsec, layer));
	if (cdvdman_fs_cdsec != dsec || cdvdman_fs_layer != layer) {
		if (cdvdman_fs_layer != layer) {
			if (!CD_newmedia(layer))
				return -ENOENT;
			cdvdman_fs_cache = 1;
		}
		if (!CD_cachefile(dsec, layer))
			return -ENOENT;
	}
	if (cdvdman_filetbl[index].name[0] != '\0') { /* NOTE: bug: unchecked index past a full table. */
		VERBOSE_PRINTF(1, ("%s:  found dir_point %d\n", cdvdman_filetbl[index].name, index));
		memcpy(fp, &cdvdman_filetbl[index], sizeof(sceCdlFILE));
		return 1;
	}
	return 0;
}

static int cdvdman_cmpname(const char *p, const char *q)
{
	return !strncmp(p, q, ISO_COMPARE_BYTES);
}

/* Reads the path table of a layer of a new disc into cdvdman_dirtbl. */
static int CD_newmedia(int layer)
{
	u_int disktype;
	int i;
	iso9660_path *path;
	u_int ptsector;

	disktype = sceCdGetDiskType();
	if (disktype != SCECdPS2DVD && disktype != SCECdPS2CD && disktype != SCECdPS2CDDA && disktype != SCECdPSCD
	    && disktype != SCECdPSCDDA && disktype != SCECdIllegalMedia && disktype != SCECdDVDV
	    && disktype != SCECdDVDVR) {
		VERBOSE_PRINTF(1, ("CD_newmedia: Illegal disc media type =%d\n", disktype));
		return 0;
	}
	cdvdman_fs_base2 = 0;
	if (disktype == SCECdPS2DVD) {
		if (!DvdDual_infochk()) {
			VERBOSE_PRINTF(1, ("CD_newmedia: Get DvdDual_infochk fail\n"));
			return 0;
		}
		cdvdman_fs_base2 = layer ? cdvdman_istruct.layer_1_lsn : 0;
	}
	if (disc_read(1, cdvdman_fs_base2 + PVD_SECTOR, cdvdman_fs_rbuf, layer) != 1) {
		VERBOSE_PRINTF(1, ("CD_newmedia: Read error in disc_read(PVD)\n"));
		return 0;
	}
	if (strncmp(&cdvdman_fs_rbuf[PVD_ID], "CD001", 5) != 0) {
		VERBOSE_PRINTF(1, ("CD_newmedia: Disc format error in cd_read(PVD)\n"));
		return 0;
	}
	switch (disktype) {
	case SCECdPS2DVD:
	case SCECdDVDVR:
	case SCECdDVDV:
		VERBOSE_PRINTF(1, ("CD_newmedia: DVD Read mode\n"));
		ptsector = DVD_PATH_TABLE;
		break;
	case SCECdPSCD:
	case SCECdPSCDDA:
	case SCECdPS2CD:
	case SCECdPS2CDDA:
		VERBOSE_PRINTF(1, ("CD_newmedia: CD Read mode\n"));
		memcpy(&ptsector, &cdvdman_fs_rbuf[PVD_PATH_TABLE_L], sizeof(ptsector));
		break;
	}
	if (disc_read(1, cdvdman_fs_base2 + ptsector, cdvdman_fs_rbuf, layer) != 1) {
		VERBOSE_PRINTF(1, ("CD_newmedia: Read error (PT:%08x)\n", ptsector));
		return 0;
	}
	path = (iso9660_path *)cdvdman_fs_rbuf;
	VERBOSE_PRINTF(2, ("CD_newmedia: sarching dir..\n"));
	for (i = 0;
	    i < ISO_MAX_DIRS && path < (iso9660_path *)&cdvdman_fs_rbuf[sizeof(cdvdman_fs_rbuf)] && path->name_len != 0;
	    i++) {
		memcpy(&cdvdman_dirtbl[i].extent, path->extent, sizeof(path->extent));
		cdvdman_dirtbl[i].parent = path->parent[0];
		cdvdman_dirtbl[i].number = i + 1;
		memcpy(cdvdman_dirtbl[i].name, path->name, path->name_len);
		cdvdman_dirtbl[i].name[path->name_len] =
		    '\0'; /* NOTE: bug: no room for a full name and its terminator */
		path = (iso9660_path *)((char *)path + (path->name_len + 8 + (path->name_len & 1)));
		VERBOSE_PRINTF(2,
		    ("\t%08x,%04x,%04x,%s\n", cdvdman_dirtbl[i].extent, cdvdman_dirtbl[i].number,
		        cdvdman_dirtbl[i].parent, cdvdman_dirtbl[i].name));
	}
	if (i < ISO_MAX_DIRS)
		cdvdman_dirtbl[i].parent = 0;
	cdvdman_fs_cdsec = 0;
	cdvdman_fs_layer = layer;
	VERBOSE_PRINTF(2, ("CD_newmedia: %d dir entries found\n", i));
	return 1;
}

/* the number of the directory name in the directory parent, -1 if none */
static int cdvdman_finddir(int parent, const char *name)
{
	int i;

	for (i = 0; i < ISO_MAX_DIRS && cdvdman_dirtbl[i].parent != 0; i++) {
		if (cdvdman_dirtbl[i].parent == parent && strcmp(name, cdvdman_dirtbl[i].name) == 0)
			return i + 1;
	}
	return -1;
}

/* Reads the directory dsec of the path table into cdvdman_filetbl. */
static int CD_cachefile(int dsec, int layer)
{
	iso9660_dirent *dirent;
	int i;
	u_int year;
	u_int lsn;

	if (dsec == cdvdman_fs_cdsec)
		return 1;
	if (layer)
		lsn = cdvdman_fs_base2 + (cdvdman_dirtbl + dsec - 1)->extent;
	else
		lsn = (cdvdman_dirtbl + dsec - 1)->extent;
	if (disc_read(1, lsn, cdvdman_fs_rbuf, layer) != 1) {
		VERBOSE_PRINTF(1, ("CD_cachefile: dir not found\n"));
		cdvdman_fs_cdsec = 0;
		return 0;
	}
	VERBOSE_PRINTF(2, ("CD_cachefile: searching...\n"));
	for (i = 0, dirent = (iso9660_dirent *)cdvdman_fs_rbuf; i < ISO_MAX_FILES
	    && dirent < (iso9660_dirent *)&cdvdman_fs_rbuf[sizeof(cdvdman_fs_rbuf)] && dirent->length != 0;
	    i++, dirent = (iso9660_dirent *)((char *)dirent + dirent->length)) {
		memcpy(&lsn, dirent->extent, sizeof(lsn));
		cdvdman_filetbl[i].lsn = lsn;
		memcpy(&cdvdman_filetbl[i].size, dirent->size, sizeof(cdvdman_filetbl[i].size));
		year = dirent->date[0] + 1900;
		cdvdman_filetbl[i].date[7] = year >> 8;
		cdvdman_filetbl[i].date[6] = year;
		cdvdman_filetbl[i].date[5] = dirent->date[1];
		cdvdman_filetbl[i].date[4] = dirent->date[2];
		cdvdman_filetbl[i].date[3] = dirent->date[3];
		cdvdman_filetbl[i].date[2] = dirent->date[4];
		cdvdman_filetbl[i].date[1] = dirent->date[5];
		cdvdman_filetbl[i].flag = dirent->flags;
		switch (i) {
		case 0:
			strcpy(cdvdman_filetbl[0].name, ".");
			break;
		case 1:
			strcpy(cdvdman_filetbl[1].name, "..");
			break;
		default:
			memcpy(cdvdman_filetbl[i].name, dirent->name, dirent->name_len);
			cdvdman_filetbl[i].name[dirent->name_len] = '\0'; /* NOTE: bug: long file names overrun name */
			break;
		}
		VERBOSE_PRINTF(2,
		    ("\t lsn %d size %d name:%d:%s %d/%d/%d %d:%d:%d\n", cdvdman_filetbl[i].lsn,
		        cdvdman_filetbl[i].size, dirent->name_len, cdvdman_filetbl[i].name, year,
		        cdvdman_filetbl[i].date[5], cdvdman_filetbl[i].date[4], cdvdman_filetbl[i].date[3],
		        cdvdman_filetbl[i].date[2], cdvdman_filetbl[i].date[1]));
	}
	cdvdman_fs_cdsec = dsec;
	if (i < ISO_MAX_FILES)
		cdvdman_filetbl[i].name[0] = '\0';
	VERBOSE_PRINTF(2, ("CD_cachefile: %d files found\n", i));
	return 1;
}

/* Reads size sectors at loc for the search; size if it went well, else 0. */
static int disc_read(int size, int loc, void *buffer, int layer)
{
	sceCdRMode rmode;

	rmode.trycount = CD_READ_TRIES;
	if (cdvdman_l0check(layer))
		cdvdman_srchspd = SCECdSpinStm;
	switch (cdvdman_srchspd) {
	case SCECdSpinX1:
		rmode.spindlctrl = SCECdSpinX1;
		break;
	case SCECdSpinX2:
		rmode.spindlctrl = SCECdSpinX2;
		break;
	case SCECdSpinX4:
		rmode.spindlctrl = SCECdSpinX4;
		break;
	case SCECdSpinStm:
		rmode.spindlctrl = SCECdSpinStm;
		break;
	default:
		rmode.spindlctrl = SCECdSpinNom;
		break;
	}
	rmode.datapattern = SCECdSecS2048;
	VERBOSE_PRINTF(1, ("loc= %d size= %d\n", loc, size));
	if (!sceCdRE(loc, size, buffer, &rmode))
		return 0;
	sceCdSync(CD_SYNC_TIMEOUT);
	if (sceCdGetError() == SCECdErNO)
		return size;
	VERBOSE_KPRINTF(1, ("cd_read: error code %x\n", sceCdGetError()));
	return 0;
}
