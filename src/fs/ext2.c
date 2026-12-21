/*
 * Read-only ext2: mounting a Linux partition, looking up paths and mapping
 * file offsets to blocks, through the cache of disk blocks of hdd.c.
 */

#include <stdlib.h>
#include <string.h>
#include "fio.h"
#include "boot/cpu.h"
#include "boot/dbg.h"
#include "boot/util.h"
#include "ext2.h"

#ifdef EXT2_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

#define EXT2_MAXSYMLINKS 20
#define EXT2_PATH_SIZE  0x800
#define EXT2_SB_SECTOR  (EXT2_SUPER_OFFSET / HDD_SECTOR_SIZE)

#define S_IFMT          0xf000
#define S_IFLNK         0xa000

static char ext2_sbbuf[sizeof(struct ext2_super_block)] __attribute__((aligned(EE_CACHE_LINE_SIZE)));
char ext2_path[EXT2_PATH_SIZE] = "";         /* the path being looked up */
char ext2_name[EXT2_NAME_LEN + 1] = "";      /* one component of it */
char ext2_link[EXT2_PATH_SIZE] = "";         /* the target of a symbolic link */

/* Reads the super block and the group descriptors of the file system on fd. */
struct ext2_fs *ext2_mount(int fd)
{
	struct ext2_fs *fs;
	struct bcache *cb;
	int blksize;
	int size;
	int blk;
	int off;

	DPRINTF(("ext2_mount\n"));
	hdd_prepare(fd);
	fs = malloc(sizeof(*fs));
	hdd_read(fd, ext2_sbbuf, EXT2_SB_SECTOR, sizeof(ext2_sbbuf));
	hdd_read(fd, ext2_sbbuf + HDD_SECTOR_SIZE, EXT2_SB_SECTOR + 1,
	    sizeof(ext2_sbbuf)); /* NOTE: bug: writes one sector past the buffer */
	fs->sb = *(struct ext2_super_block *)ext2_sbbuf;
	if (fs->sb.s_magic == EXT2_SUPER_MAGIC) {
		blksize = EXT2_MIN_BLOCK_SIZE << fs->sb.s_log_block_size;
		fs->blksize = blksize;
		fs->dir_size = blksize * EXT2_NDIR_BLOCKS;
		fs->ind_size = blksize / sizeof(unsigned int) * blksize;
		fs->addr_per_block = blksize / sizeof(unsigned int);
		fs->inodes_per_block = blksize / sizeof(struct ext2_inode);
		fs->ngroups = (fs->sb.s_blocks_count - fs->sb.s_first_data_block + fs->sb.s_blocks_per_group - 1)
		    / fs->sb.s_blocks_per_group;
		size = (fs->ngroups * sizeof(struct ext2_group_desc) + blksize - 1) / blksize * blksize;
		DPRINTF(
		    ("ext2_mount: block size %d, %d groups, %d bytes of descriptors\n", blksize, fs->ngroups, size));
		fs->gd = malloc(size);
		bcache_init(fd, blksize);
		blk = fs->sb.s_first_data_block + 1;
		for (off = 0; size > 0; off += blksize) {
			cb = bcache_get(blk++);
			memcpy((char *)fs->gd + off, cb->data, blksize);
			bcache_put(cb, BCACHE_DROP);
			size -= blksize;
		}
		return fs;
	}
	free(fs);
	return NULL;
}

void ext2_umount(struct ext2_fs *fs)
{
	bcache_flush();
	free(fs->gd);
	free(fs);
}

/* Reads inode ino into fs->inode. */
int ext2_iget(struct ext2_fs *fs, int ino)
{
	struct bcache *cb;
	int blk;
	int off;

	ino--;
	blk = fs->gd[ino / fs->sb.s_inodes_per_group].bg_inode_table
	    + ino % fs->sb.s_inodes_per_group / fs->inodes_per_block;
	off = ino % fs->inodes_per_block;
	cb = bcache_get(blk);
	fs->inode = ((struct ext2_inode *)cb->data)[off];
	bcache_put(cb, BCACHE_KEEP);
	return 0;
}

/* Maps byte offsets through direct, single and double indirect blocks only. */
int ext2_bmap(struct ext2_fs *fs, int pos, int *blk)
{
	struct bcache *cb;
	int ind;

	if (pos < fs->dir_size) {
		*blk = fs->inode.i_block[pos / fs->blksize];
		return 0;
	}
	if (pos < fs->dir_size + fs->ind_size) {
		cb = bcache_get(fs->inode.i_block[EXT2_IND_BLOCK]);
		pos -= fs->dir_size;
		*blk = ((int *)cb->data)[pos / fs->blksize];
		bcache_put(cb, BCACHE_KEEP);
		return 0;
	} else {
		pos -= fs->dir_size + fs->ind_size;
		cb = bcache_get(fs->inode.i_block[EXT2_DIND_BLOCK]);
		ind = ((int *)cb->data)[pos / fs->ind_size];
		bcache_put(cb, BCACHE_KEEP);
		cb = bcache_get(ind);
		*blk = ((int *)cb->data)[pos / fs->blksize % fs->addr_per_block];
		bcache_put(cb, BCACHE_KEEP);
		return 0;
	}
}

/* Returns the inode of name in directory dir, or 0 if it is not there. */
static int ext2_lookup(struct ext2_fs *fs, int dir, const char *name)
{
	char buf[EXT2_NAME_LEN + 1];
	struct bcache *cb;
	struct ext2_dir_entry_2 *de, *end;
	int pos;
	int blk;

	ext2_iget(fs, dir);
	for (pos = 0; pos < fs->inode.i_size; pos += fs->blksize) {
		ext2_bmap(fs, pos, &blk);
		cb = bcache_get(blk);
		de = (struct ext2_dir_entry_2 *)cb->data;
		end = (struct ext2_dir_entry_2 *)((char *)de + fs->blksize);
		for (; de < end; de = (struct ext2_dir_entry_2 *)((char *)de + de->rec_len)) {
			if (de->inode == 0) {
				continue;
			}
			strncpy(buf, de->name, de->name_len);
			buf[de->name_len] = '\0';
			if (strcmp(buf, name) == 0) {
				bcache_put(cb, BCACHE_KEEP);
				return de->inode;
			}
		}
		bcache_put(cb, BCACHE_KEEP);
	}
	return 0;
}

/* Copies the target of the symbolic link in fs->inode to buf. Short targets
   are kept in the block pointers themselves. */
static void ext2_readlink(struct ext2_fs *fs, char *buf)
{
	struct bcache *cb;
	int blk = 0;

	if (fs->inode.i_blocks == 0) {
		strcpy(buf, (char *)fs->inode.i_block);
		return;
	}
	ext2_bmap(fs, 0, &blk);
	cb = bcache_get(blk);
	memcpy(buf, cb->data, fs->inode.i_size + 1);
	bcache_put(cb, BCACHE_DROP);
}

/* Returns the inode of path, following symbolic links, or 0 if it is not
   found. Relative paths start at the root directory. */
int ext2_namei(struct ext2_fs *fs, const char *path)
{
	int nlinks = 0;
	char *p, *q;
	int ino;
	int dir;
	int len;

	DPRINTF(("ext2_namei\n"));
	memset(ext2_path, 0, sizeof(ext2_path));
	if (path[0] != '/') {
		ext2_path[0] = '/';
	}
	strcat(ext2_path, path);
	if (ext2_path[1] == '\0') {
		return EXT2_ROOT_INO;
	}
restart:
	dir = EXT2_ROOT_INO;
	p = &ext2_path[1];
next:
	q = strchr(p, '/');
	if (q != NULL) {
		len = q - p;
		strncpy(ext2_name, p, len);
		ext2_name[len] = '\0';
	} else {
		strcpy(ext2_name, p);
		q = p + strlen(ext2_name);
	}
	ino = ext2_lookup(fs, dir, ext2_name);
	if (ino == 0) {
		DPRINTF(("ext2_namei: %s not found\n", ext2_name));
		return 0;
	}
	ext2_iget(fs, ino);
	if ((fs->inode.i_mode & S_IFMT) == S_IFLNK) {
		if (++nlinks > EXT2_MAXSYMLINKS) {
			return 0;
		}
		ext2_readlink(fs, ext2_link);
		strcat(ext2_link, q);
		strcpy(ext2_path, ext2_link);
		p = ext2_path;
		if (ext2_link[0] != '/') {
			/* relative to the directory containing the link */
			goto next;
		}
		goto restart;
	}
	if (*q == '\0') {
		return ino;
	}
	dir = ino;
	p = q + 1;
	goto next;
}
