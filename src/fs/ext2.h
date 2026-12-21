#ifndef EXT2_H
#define EXT2_H

/*
 * Read-only access to the ext2 file systems on the Linux partitions of the
 * HDD. The on-disk structures are those of Linux's ext2_fs.h.
 */

#define EXT2_SUPER_OFFSET 1024  /* bytes from the start of the file system */
#define EXT2_SUPER_MAGIC 0xEF53
#define EXT2_MIN_BLOCK_SIZE 1024
#define EXT2_NAME_LEN    255
#define EXT2_ROOT_INO    2
#define EXT2_NDIR_BLOCKS 12
#define EXT2_IND_BLOCK   EXT2_NDIR_BLOCKS
#define EXT2_DIND_BLOCK  (EXT2_IND_BLOCK + 1)
#define EXT2_TIND_BLOCK  (EXT2_DIND_BLOCK + 1)
#define EXT2_N_BLOCKS    (EXT2_TIND_BLOCK + 1)

struct ext2_super_block {
	unsigned int s_inodes_count;
	unsigned int s_blocks_count;
	unsigned int s_r_blocks_count;
	unsigned int s_free_blocks_count;
	unsigned int s_free_inodes_count;
	unsigned int s_first_data_block;
	unsigned int s_log_block_size;
	int s_log_frag_size;
	unsigned int s_blocks_per_group;
	unsigned int s_frags_per_group;
	unsigned int s_inodes_per_group;
	unsigned int s_mtime;
	unsigned int s_wtime;
	unsigned short s_mnt_count;
	short s_max_mnt_count;
	unsigned short s_magic;
	unsigned short s_state;
	unsigned short s_errors;
	unsigned short s_minor_rev_level;
	unsigned int s_lastcheck;
	unsigned int s_checkinterval;
	unsigned int s_creator_os;
	unsigned int s_rev_level;
	unsigned short s_def_resuid;
	unsigned short s_def_resgid;
	unsigned int s_first_ino;
	unsigned short s_inode_size;
	unsigned short s_block_group_nr;
	unsigned int s_feature_compat;
	unsigned int s_feature_incompat;
	unsigned int s_feature_ro_compat;
	unsigned char s_uuid[16];
	char s_volume_name[16];
	char s_last_mounted[64];
	unsigned int s_algorithm_usage_bitmap;
	unsigned char s_prealloc_blocks;
	unsigned char s_prealloc_dir_blocks;
	unsigned short s_padding1;
	unsigned int s_reserved[204];
};

struct ext2_group_desc {
	unsigned int bg_block_bitmap;
	unsigned int bg_inode_bitmap;
	unsigned int bg_inode_table;
	unsigned short bg_free_blocks_count;
	unsigned short bg_free_inodes_count;
	unsigned short bg_used_dirs_count;
	unsigned short bg_pad;
	unsigned int bg_reserved[3];
};

struct ext2_inode {
	unsigned short i_mode;
	unsigned short i_uid;
	unsigned int i_size;
	unsigned int i_atime;
	unsigned int i_ctime;
	unsigned int i_mtime;
	unsigned int i_dtime;
	unsigned short i_gid;
	unsigned short i_links_count;
	unsigned int i_blocks;
	unsigned int i_flags;
	unsigned int l_i_reserved1;
	unsigned int i_block[EXT2_N_BLOCKS];
	unsigned int i_generation;
	unsigned int i_file_acl;
	unsigned int i_dir_acl;
	unsigned int i_faddr;
	unsigned char l_i_frag;
	unsigned char l_i_fsize;
	unsigned short i_pad1;
	unsigned int l_i_reserved2[2];
};

struct ext2_dir_entry_2 {
	unsigned int inode;
	unsigned short rec_len;     /* bytes to the next entry */
	unsigned char name_len;
	unsigned char file_type;
	char name[EXT2_NAME_LEN];   /* name_len bytes, no NUL required */
};

/* A mounted file system and the inode of the file open on it. */
struct ext2_fs {
	struct ext2_super_block sb;
	struct ext2_inode inode;
	struct ext2_group_desc *gd;
	int blksize;
	int inodes_per_block;
	int ngroups;
	int dir_size;      /* bytes reached through the direct blocks */
	int ind_size;      /* bytes reached through one indirect block */
	int addr_per_block;
	int unused_49C;             /* unused, but part of the layout */
};

struct ext2_fs *ext2_mount(int fd);
void ext2_umount(struct ext2_fs *fs);
int ext2_iget(struct ext2_fs *fs, int ino);
int ext2_namei(struct ext2_fs *fs, const char *path);
int ext2_bmap(struct ext2_fs *fs, int pos, int *blk);

#endif /* EXT2_H */
