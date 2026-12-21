/* MCMAN 2.27: what the files of the module share. */

#ifndef MCMAN_INTERNAL_H
#define MCMAN_INTERNAL_H

#include <types.h>
#include <ioman.h>
#include <sio2man.h>
#include <mcman.h>

#define MIN(a, b)           ((a) > (b) ? (b) : (a))
#define MAX(a, b)           ((a) > (b) ? (a) : (b))

#define MCMAN_MAXPORT       2
#define MCMAN_MAXSLOT       4
#define MCMAN_MAXFD         3       /* the files open at once */

#define MCMAN_CLUSTERSIZE   1024
#define MCMAN_FATENTRIES    (MCMAN_CLUSTERSIZE / 4)

/* PS2 transfer sizes and limits of the block and FAT caches. */
#define MC_SPARE_SIZE(bytes)        ((bytes) / 32)
#define MC_MAX_SPARE_SIZE           MC_SPARE_SIZE(MCMAN_CLUSTERSIZE)
#define MC_RAW_PAGE_SIZE            (MCMAN_CLUSTERSIZE + MC_MAX_SPARE_SIZE)
#define MC_BLOCK_SPARE_SIZE         (MC_MAX_CLUSTERS_PER_BLOCK * MC_MAX_SPARE_SIZE)
#define MC_CHUNKSIZE                128
#define MC_ECC_BYTES_PER_CHUNK      3
#define MC_MAX_PAGES_PER_BLOCK      32
#define MC_MAX_CLUSTERS_PER_BLOCK   16
#define MC_MAX_IFC_CLUSTERS         32
/* Only the first half of the 32 bad block slots is used on PS2 cards. */
#define MC_MAX_BAD_BLOCKS           16

/* the card's physical characteristics, in the superblock */
#define CF_USE_ECC          0x01
#define CF_BAD_BLOCK        0x08
#define CF_ERASE_ZEROES     0x10

/* the format of a card, as McGetFormat gives it */
#define MC_FORMAT_UNKNOWN   0
#define MC_FORMATTED        1
#define MC_UNFORMATTED      -1

/* the results of a probe of a PS2 card, below sceMcResFailReplace */
#define sceMcResFailResetAuth   -11
#define sceMcResFailDetect      -12     /* no card answered */
#define sceMcResFailDetect2     -13
#define sceMcResFailSetSpeed    -14
#define sceMcResFailAuth        -90

/* the commands of a PS2 card, see mcman_sio2packet_add() */
enum {
	MC_CMD_END = -2,
	MC_CMD_CLEAR = -1,
	MC_CMD_PROBE = 0,
	MC_CMD_ERASE_END,
	MC_CMD_ERASE,
	MC_CMD_WRITE,
	MC_CMD_READ,
	MC_CMD_24,
	MC_CMD_25,
	MC_CMD_GETSPEC,
	MC_CMD_SETTERM,
	MC_CMD_GETTERM,
	MC_CMD_WRITEDATA,
	MC_CMD_READDATA,
	MC_CMD_RW_END,
	MC_CMD_ERASE_BLOCK,
	MC_CMD_WRITEECC,
	MC_CMD_READECC,
	MC_CMD_SETSPEED,
	MC_CMD_RESETAUTH
};

/* A cluster in the cache */
typedef struct {
	int cluster;
	u_char *cl_data;
	short mc_slot;
	char wr_flag;               /* PS2 dirty flag or a bit per dirty PS1 frame */
	char mc_port;
	char rd_flag;               /* 1 for a new cluster that needs no backup */
	u_char unused[3]; /* unused, but part of the layout */
} McCacheEntry;

/* the clusters of the root directory of a card, in the order of its FAT chain; -1 unknown */
#define MC_FATCACHE_SIZE    (1 + MCMAN_FATENTRIES * 2)
typedef struct {
	int entry[MC_FATCACHE_SIZE];
} McFatCache;

/* the entries of a root directory whose clusters are kept */
#define MC_FATCACHE_MAXENT  (MC_FATCACHE_SIZE * (MCMAN_CLUSTERSIZE / sizeof(McFsEntry)))

/* the entries of a FAT cluster: a cluster in use has bit 31 set, the last one is -1 */
#define MC_FAT_INUSE        0x80000000
#define MC_FAT_END          -1
#define MC_FAT_BAD          -3

/* Top bit of the block number saved in the backup log. */
#define MC_BACKUP_MARKER    0x80000000

/* the modes of the entries "." and "..", and of ".." in the root directory */
#define MC_DIR_MODE         (sceMcFileAttrExists | sceMcFile0400 | sceMcFileAttrSubdir \
                             | sceMcFileAttrExecutable | sceMcFileAttrWriteable | sceMcFileAttrReadable)
#define MC_FILE_MODE        (sceMcFileAttrExists | sceMcFile0400 | sceMcFileAttrFile \
                             | sceMcFileAttrExecutable | sceMcFileAttrWriteable | sceMcFileAttrReadable)
#define MC_ROOTPARENT_MODE  (sceMcFileAttrExists | sceMcFileAttrHidden | sceMcFile0400 \
                             | sceMcFileAttrSubdir | sceMcFileAttrExecutable | sceMcFileAttrWriteable)

/* A directory entry of a PS2 card */
typedef struct {
	u_short mode;               /* sceMcFileAttr* */
	u_short reserve1;
	int length;                 /* the bytes of a file, the entries of a directory */
	sceMcStDateTime created;
	int cluster;                /* the first cluster */
	u_int dir_entry;            /* in "." of a directory: its entry in the parent */
	sceMcStDateTime modified;
	u_int attr;
	u_int unused2[7]; /* unused, but part of the layout */
	u_char name[32];
	u_char unused3[416]; /* unused, but part of the layout */
} McFsEntry;

/* what mcman_setinfo2() sets besides the sceMcFileInfo* items */
#define MC_INFO_RESERVE2    0x0008      /* Reserve2, to the attr word */
#define MC_INFO_NAME        0x0010      /* EntryName, a new name in the same directory */
#define MC_INFO_MODE        0x0200      /* the attributes, as sceMcFileInfoAttr */

/* the attributes McSetFileInfo may change when PS1 cards are not used */
#define MC_SETINFO_MODE     (sceMcFileAttrPS1 | sceMcFileAttrPDAExec | sceMcFileAttrDupProhibit \
                             | sceMcFileAttrExecutable | sceMcFileAttrWriteable | sceMcFileAttrReadable)

/*
 * An entry of the directory of a PS1 card: a frame of block 0 for each of
 * the other fifteen blocks. A file is a chain of blocks; the entry of its
 * first block holds its name and size.
 */
typedef struct {
	int mode;                   /* PS1_MODE_* */
	int length;                 /* the size of the file, in the entry of its first block */
	short linked_block;         /* the next block of the file, -1 for the last */
	char name[20];
	u_char name_end;            /* zero: ends a name of 20 characters */
	u_char unused1; /* unused, but part of the layout */
	sceMcStDateTime created;    /* kept by a PS2 for the files it writes */
	int attr;
	u_short file_mode;
	u_short reserve1;
	sceMcStDateTime modified;
	int byte_size;
	u_char unused2[65]; /* unused, but part of the layout */
	u_char has_metadata;        /* 1: created, modified and byte_size are set */
	u_char pda_app;             /* 1: a PDA application */
	u_char edc;                 /* the XOR of the bytes before it */
} McFsEntryPS1;

/* a block: a file takes whole blocks; block 0 holds the directory */
#define PS1_BLOCKSIZE       8192
#define PS1_NBLOCKS         15

/* the state of a block: in use or free (high nibble), and its place in its file (low nibble) */
#define PS1_MODE_INUSE      0x50
#define PS1_MODE_FREE       0xa0
#define PS1_MODE_FIRST      0x01
#define PS1_MODE_MIDDLE     0x02
#define PS1_MODE_LAST       0x03
#define PS1_MODE_MASK       0xf0
#define PS1_PART_MASK       0x0f

/* where mcman_cachedirentry() found an entry */
typedef struct {
	int cluster;                /* the cluster of its directory */
	int fsindex;                /* its index there */
	int maxent;                 /* the entries of the directory */
	u_int unused; /* unused, but part of the layout */
} McCacheDir;

/* the part of page zero copied into MCDevInfo */
#define MC_SUPERBLOCK_RESERVED 0xff00
#define MC_SUPERBLOCK_SIZE  0x154

#define SUPERBLOCK_MAGIC    "Sony PS2 Memory Card Format "
#define SUPERBLOCK_VERSION  "1.2.0.0"

/* unexpected status on the short PS1 probe */
#define PS1_PROBE_BAD_STATUS (-14)

/* a PS1 frame */
#define PS1_PAGESIZE        128

/* An open file */
typedef struct {
	char status;                /* in use */
	char wrflag;                /* opened for writing */
	char rdflag;                /* for reading */
	char unknown1; /* unused, but part of the layout */
	char drdflag;               /* a directory, opened for dread */
	char entry_dirty;           /* its entry is to be updated on close */
	short port;
	short slot;
	short unknown3; /* unused, but part of the layout */
	int position;
	int filesize;
	int freeclink;              /* the first cluster of the file, -1 while it has none */
	int clink;                  /* the cluster of the position */
	int clust_offset;           /* the index of that cluster in the file */
	u_int cluster;              /* the cluster of the file's entry */
	u_int fsindex;              /* its index there */
	u_int parent_cluster;
	u_int parent_fsindex;
} MC_FHANDLE;

/* A card: its superblock as read from it, and what is worked out from it */
typedef struct {
	char magic[28];             /* SUPERBLOCK_MAGIC */
	u_char version[12];
	short pagesize;
	short pages_per_cluster;
	short blocksize;            /* the pages of an erase block */
	u_short unused; /* unused, but part of the layout */
	int clusters_per_card;
	int alloc_offset;           /* the first cluster of the file system, after the FAT */
	int alloc_end;
	u_int rootdir_cluster;
	int backup_block1;          /* the block a write is saved to while it is done */
	int backup_block2;          /* its state */
	u_char unused2[8]; /* unused, but part of the layout */
	int ifc_list[MC_MAX_IFC_CLUSTERS];
	int bad_block_list[32];
	u_char cardtype;
	u_char cardflags;           /* CF_* */
	u_short unused3; /* unused, but part of the layout */
	int cluster_size;
	int FATentries_per_cluster;
	int clusters_per_block;
	int cardform;
	u_int cwd_cluster;          /* the current directory: the cluster of its entry */
	u_int cwd_fsindex;          /* and the index of its entry there */
	int free_search_start;      /* where the search for a free cluster starts */
	int max_allocatable_clusters;
	u_int unknown3; /* unused, but part of the layout */
	u_int unknown4; /* unused, but part of the layout */
	int unknown5; /* unused, but part of the layout */
	int freeclusters;           /* the free clusters, once counted; -1 until then */
} MCDevInfo;

extern MCDevInfo mcman_devinfos[MCMAN_MAXPORT][MCMAN_MAXSLOT];
extern MC_FHANDLE mcman_fdtable[MCMAN_MAXFD];
extern int PS1CardFlag;

/* mcman.c */
int mcman_chrpos(const u_char *str, int chr);
void mcman_wmemset(void *buf, u_int size, int value);
int mcman_calcEDC(void *buf, int size);
int mcman_checkpath(const u_char *str);
int mcman_isdotentry(const u_char *path);
int mcman_checkdirpath(const u_char *name, const u_char *pattern);
void mcman_invhandles(int port, int slot);
int mcman_dread(int fd, struct dirent *dirent);
int mcman_getstat(int port, int slot, const u_char *filename, struct stat *stat);
int McRename(int port, int slot, const u_char *oldname, const u_char *newname);
int mcman_getmcrtime(sceMcStDateTime *tm);

/* mcsio2.c */
extern sio2_transfer_data_t mcman_sio2param;

/* The memory cards use SIO2 ports 2 and 3. */
#define MC_FIRST_PORT       2
#define MC_SIO2_PORT(port)  (((port) & 1) + MC_FIRST_PORT)
#define MC_DEVICE_ID        0x81

/* the status of a transfer the card answered */
#define MC_STAT_OK(stat)    (((stat) & 0xF000) == 0x1000)

void mcman_sio2transfer_init(int port, int slot);
void mcman_sio2transfer_reset(void);
void mcman_initPS2com(void);
void mcman_deinitPS2com(void);
void mcman_sio2packet_add(int port, int slot, int cmd, u_int arg);
int mcman_cardchanged(int port, int slot);
int mcman_readpage(int port, int slot, int page, void *buf, void *eccbuf);
int mcman_resetauth(int port, int slot);
int mcman_probePS2Card2(int port, int slot);
int mcman_probePS2Card(int port, int slot);
int mcman_correctdata(void *buf, void *ecc);

/* ps2mc.c */
/* the page read last, with its spare data; and for a block to write, its pages and their spare data */
extern u_char mcman_rawpage[MC_RAW_PAGE_SIZE];
extern void *mcman_pagedata[MC_MAX_PAGES_PER_BLOCK];
extern u_char mcman_eccbytes[MC_BLOCK_SPARE_SIZE];
int mcman_setdevspec(int port, int slot);
int mcman_reportBadBlocks(int port, int slot);
int mcman_checkBackupBlocks(int port, int slot);
int mcman_sparesize(int port, int slot);
int mcman_setdevinfos(int port, int slot);
int mcman_findfree2(int port, int slot, int reserve);
int mcman_format2(int port, int slot);
int McCreateDirentry(int port, int slot, int parent_cluster, int num_entries, int cluster,
    const sceMcStDateTime *ctime);
int mcman_writecluster(int port, int slot, int cluster, int flag);
int mcman_unformat2(int port, int slot);
int mcman_deletedir(int port, int slot, int cluster, int fsindex, int length);
int mcman_open2(int port, int slot, const u_char *filename, u_int flags);
int mcman_close2(int fd);
int mcman_read2(int fd, void *buffer, int nbyte);
int mcman_write2(int fd, void *buffer, int nbyte);
int mcman_dread2(int fd, struct dirent *dirent);
int mcman_getstat2(int port, int slot, const u_char *filename, struct stat *stat);
int mcman_setinfo2(int port, int slot, const u_char *filename, sceMcTblGetDir *info, int flags);
int mcman_getdir2(int port, int slot, const u_char *dirname, int flags, int maxent, sceMcTblGetDir *info);
int mcman_delete2(int port, int slot, const u_char *filename, int flags);
int mcman_chdir(int port, int slot, const u_char *newdir, u_char *currentdir);
int mcman_getentspace(int port, int slot, const u_char *dirname);
int mcman_cachedirentry(int port, int slot, const u_char *filename, McCacheDir *pcacheDir, McFsEntry **pfse,
    int match_in_use);
int mcman_getdirinfo(int port, int slot, McFsEntry *pfse, const u_char *filename, McCacheDir *pcd, int match_in_use);
int mcman_rename2(int port, int slot, const u_char *oldname, const u_char *newname);

/* ps1mc.c */
void mcman_initPS1PDAcom(void);
int mcman_deinitPS1PDAcom(void);
int McWritePS1PDACard(int port, int slot, int page, void *buf);
int McReadPS1PDACard(int port, int slot, int page, void *buf);
int mcman_setPS1devinfos(int port, int slot);
int mcman_getPS1direntry(int port, int slot, const u_char *filename, McFsEntryPS1 **pfse, int flag);
int mcman_clearPS1direntry(int port, int slot, int cluster, int flags);
int mcman_fatRseekPS1(int fd);
int mcman_fatWseekPS1(int fd);
int mcman_PS1pagetest(int port, int slot, int page);
int mcman_cachePS1dirs(int port, int slot);
int mcman_fillPS1backuparea(int port, int slot, int block);
int mcman_probePS1Card2(int port, int slot);
int mcman_probePS1Card(int port, int slot);
int mcman_probePDACard(int port, int slot);
int mcman_findfree1(int port, int slot, int reserve);
int mcman_format1(int port, int slot);
int mcman_unformat1(int port, int slot);
int mcman_open1(int port, int slot, const u_char *filename, int flags);
int mcman_close1(int fd);
int mcman_read1(int fd, void *buffer, int nbyte);
int mcman_write1(int fd, void *buffer, int nbyte);
int mcman_dread1(int fd, struct dirent *dirent);
int mcman_getstat1(int port, int slot, const u_char *filename, struct stat *stat);
int mcman_setinfo1(int port, int slot, const u_char *filename, sceMcTblGetDir *info, int flags);
int mcman_getdir1(int port, int slot, const u_char *dirname, int flags, int maxent, sceMcTblGetDir *info);
int mcman_delete1(int port, int slot, const u_char *filename, int flags);

/* a bad block being replaced by the backup block 1; its clusters are not given out */
typedef struct {
	int port;
	int slot;
	int block;                  /* > 0 while it is replaced; -1 once the backup block was */
	int cluster[MC_MAX_CLUSTERS_PER_BLOCK]; /* replacement cluster or zero */
} McBadBlock;

extern McBadBlock mcman_replacement;

/* badblock.c */
int mcman_replaceBackupBlock(int port, int slot, int block);
int mcman_fillbackupblock1(int port, int slot, int block, void **pagedata, void *eccdata);
int mcman_clearsuperblock(int port, int slot);

/* mccache.c */
void mcman_initcache(void);
int mcman_clearcache(int port, int slot);
int McFlushCache(int port, int slot);
McCacheEntry *mcman_get1stcacheEntp(void);
McCacheEntry *mcman_getcacheentry(int port, int slot, int cluster);
int mcman_flushcacheentry(McCacheEntry *mce);
int mcman_readdirentryPS1(int port, int slot, int cluster, McFsEntryPS1 **pfse);
int mcman_readclusterPS1(int port, int slot, int cluster, McCacheEntry **pmce);
int mcman_getFATindex(int port, int slot, int num);
void mcman_addcacheentry(McCacheEntry *mce);
void Mc1stCacheEntSetWrFlagOff(void);
void mcman_freecluster(int port, int slot, int cluster);
int McReadCluster(int port, int slot, int cluster, McCacheEntry **pmce);
int McReadDirEntry(int port, int slot, int cluster, int fsindex, McFsEntry **pfse);
int McSetFATentry(int port, int slot, int fat_index, int fat_entry);
int McGetFATentry(int port, int slot, int fat_index, int *fat_entry);
int McSetDirEntryState(int port, int slot, int cluster, int fsindex, int flags);

/* mcdev.c */
int mcman_initdev(void);
int mcman_deinitdev(void);

#endif /* MCMAN_INTERNAL_H */
