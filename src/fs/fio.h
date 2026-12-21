#ifndef FIO_H
#define FIO_H

/*
 * Files on the devices osdboot reads from: CD-ROM, host, memory card, the
 * Linux partitions of the HDD, memory images and PFS.
 */

#include <libmc.h>

#define FIO_CDROM 0x10000
#define FIO_HOST  0x20000
#define FIO_MC    0x30000
#define FIO_HDD   0x40000
#define FIO_MEM   0x50000
#define FIO_PFS   0x60000

#define FIO_DEVMASK 0xffff0000

/* Device code: type in the high half, unit in bits 8-15, HDD partition in bits 0-7. */
#define FIO_UNIT_SHIFT  8
#define FIO_DEVUNITMASK 0xffffff00
#define FIO_UNIT(dev)   (((dev) & 0xff00) >> FIO_UNIT_SHIFT)
#define FIO_PART(dev)   ((dev) & 0xff)
#define FIO_HDD_DEV(unit, part) (FIO_HDD + ((unit) << FIO_UNIT_SHIFT) + (part))

#define HDD_NUNITS      2       /* hdd0: and hdd1: */
#define HDD_NPARTS      64      /* the partition numbers are below this */
#define HDD_SECTOR_SIZE 512

#define FIO_MAXFILES    32
#define FIO_PATH_SIZE   1024

struct ext2_fs;

struct fio_file {
	int dev;            /* device type only, 0 for a free slot */
	int fd;             /* of the device's driver, or of the partition */
	int port;           /* of the memory card */
	int slot;
	int size;           /* ext2 file size in bytes */
	int pos;            /* byte offset in the file */
	int blkmask;        /* block size minus one */
	struct ext2_fs *fs;
	int ino;            /* inode number */
};

typedef struct fio_file FIO;

FIO *fio_fopen(const char *path, const char *mode);
FIO *fio_open(const char *path, int dev, int flags);
int fio_lseek(FIO *fp, int offset, int whence);
int fio_write(FIO *fp, const void *buf, int len);
int fio_writeall(FIO *fp, const void *buf, int len);
int fio_read(FIO *fp, void *buf, int len);
int fio_readall(FIO *fp, void *buf, int len);
int fio_size(FIO *fp);
void fio_close(FIO *fp);
int fio_parsedev(const char *path, const char **rest, int *dev, int def);
int fio_makepath(char *buf, int size, const char *path, int dev);

/* Memory cards */
#define MC_ERR_INFO     -1      /* sceMcGetInfo() failed */
#define MC_ERR_NOCARD   -2
#define MC_ERR_NOTPS2   -3      /* not a PS2 memory card */

void mc_set_flag(void);
int mc_open(int port, int slot, const char *name, int flags);
void mc_close(int fd);
int mc_lseek(int fd, int offset, int whence);
int mc_read(int fd, void *buf, int len);
int mc_write(int fd, const void *buf, int len);
void mc_error(int no, int err);
int mc_check(int port, int slot, int *changed, int *nfree);
int mc_chdir(int port, int slot, const char *path);
int mc_mkdir(int port, int slot, const char *path);
int mc_setattr(int port, int slot, const char *name, int attr);
int mc_getdir(int port, int slot, const char *name, int mode, int maxent, sceMcTblGetDir *table);
int mc_delete(int port, int slot, const char *path);
int mc_deltree(int port, int slot, const char *path, const char *keep);
int mc_rename(int port, int slot, const char *from, const char *to);

/* A table of named buffers mounted as "mem<n>:". */
struct mem_entry {
	const char *name;
	char *data;
	int size;       /* bytes */
};

struct mem_dir {
	struct mem_entry *entries;
	int count;
};

int mem_mount(struct mem_dir *dir);
int mem_umount(int unit, struct mem_dir *dir);
int mem_open(const char *name, int dev, int flags);
void mem_close(int fd);
int mem_lseek(int fd, int offset, int whence);
int mem_read(int fd, void *buf, int len);
int mem_write(int fd, const void *buf, int len);

int hdd_findpart(int dev);
int hdd_prepare(int fd);
int hdd_read(int fd, void *buf, int sector, int size);

/* One cached disk block. Blocks are reused from the front of the list. */
struct bcache {
	struct bcache *next;
	struct bcache *prev;
	int fd;
	int size;       /* bytes per block */
	char *data;
	int blk;
};

/* bcache_put(): where the block goes back on the list */
#define BCACHE_KEEP     0       /* at the tail, reused last */
#define BCACHE_DROP     1       /* at the head, reused first */

int bcache_init(int fd, int size);
void bcache_flush(void);
struct bcache *bcache_get(int blk);
void bcache_put(struct bcache *cb, int front);

#endif /* FIO_H */
