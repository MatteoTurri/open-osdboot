/*
 * The file system of a PS2 card: the superblock in page 0, the FAT reached
 * through the indirect FAT, and the directories, entries of 512 bytes in
 * clusters of their own.
 */

#include <sysclib.h>
#include "mcman_internal.h"

/* Round down to thousands of clusters and count the root separately. */
#define MC_ALLOC_TARGET(clusters) ((clusters) / 1000 * 1000 + 1)

/* Results of a path lookup and of a single directory component lookup. */
enum {
	MC_PATH_FOUND,
	MC_PATH_NEW,
	MC_PATH_MISSING,
	MC_PATH_HIDDEN
};
enum {
	MC_ENTRY_FOUND,
	MC_ENTRY_MISSING,
	MC_ENTRY_HIDDEN,
	MC_DOT_HIDDEN
};

u_char mcman_rawpage[MC_RAW_PAGE_SIZE];
void *mcman_pagedata[MC_MAX_PAGES_PER_BLOCK];
u_char mcman_eccbytes[MC_BLOCK_SPARE_SIZE];

/*
 * Copies of entries: [0] the time of a file being closed, for its directory;
 * [1] the directory being searched; [2] the entry being opened, [3] its
 * directory.
 */
static McFsEntry mcman_dircache[4];

/* the block mcman_writecluster() tested last, and what it found */
static int mcman_wr_port = -1;
static int mcman_wr_slot = -1;
static int mcman_wr_block = -1;
static int mcman_wr_result = -10;

/*
 * The directory McGetDir() lists, kept from a first call (flags 0) for the
 * next ones: its first cluster (-1 without one), its entries and the next of
 * them; its path and the name to match in it.
 */
static int mcman_curdircluster = -1;
static int mcman_curdirmaxent;
static int mcman_curdirlength;
static u_char mcman_curdirpath[MC_PATH_SIZE];
static const u_char *mcman_curdirname;

/* for mcman_rename2(): the entry read last, and copies of the entries of both names */
static McFsEntry *mcman_rnfse;
static McFsEntry mcman_rnsrc;
static McFsEntry mcman_rndst;

/* the spare area includes three ECC bytes per chunk */
int mcman_sparesize(int port, int slot)
{
	return MC_SPARE_SIZE(mcman_devinfos[port][slot].pagesize);
}

int mcman_setdevspec(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int cardsize;

	if (McGetCardSpec(port, slot, &mcdi->pagesize, &mcdi->blocksize, &cardsize, &mcdi->cardflags)
	    != sceMcResSucceed)
		return sceMcResFullDevice;

	mcdi->pages_per_cluster = MCMAN_CLUSTERSIZE / mcdi->pagesize;
	cardsize /= mcdi->blocksize;
	mcdi->cluster_size = MCMAN_CLUSTERSIZE;
	mcdi->cwd_fsindex = 0;
	mcdi->free_search_start = 0;
	mcdi->unused = MC_SUPERBLOCK_RESERVED;
	mcdi->FATentries_per_cluster = MCMAN_FATENTRIES;
	mcdi->unknown5 = mcdi->freeclusters = -1;
	mcdi->cwd_cluster = mcdi->rootdir_cluster;
	mcdi->clusters_per_block = mcdi->blocksize / mcdi->pages_per_cluster;
	mcdi->clusters_per_card = cardsize * mcdi->clusters_per_block;

	return sceMcResSucceed;
}

/*
 * Check the first two pages of each block for sceMcResNoFormat. Without
 * ECC, also count bytes opposite to the erased value across both pages.
 * Half a page's worth marks the block bad.
 */
int mcman_reportBadBlocks(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int block, page, i, r;
	int bad_blocks, err_cnt, err_limit, stuck_byte;

	mcman_wmemset(mcdi->bad_block_list, sizeof(mcdi->bad_block_list), -1);

	bad_blocks = 0;
	if (!(mcdi->cardflags & CF_BAD_BLOCK))
		return sceMcResSucceed;

	err_limit = mcdi->pagesize / 2;

	/* the value an erased byte never reads */
	stuck_byte = 0;
	if (mcdi->cardflags & CF_ERASE_ZEROES)
		stuck_byte = 0xff;

	for (block = 0; block < mcdi->clusters_per_card / mcdi->clusters_per_block; block++) {
		if (bad_blocks >= MC_MAX_BAD_BLOCKS)
			break;

		err_cnt = 0;
		for (page = 0; page < 2; page++) {
			r = McReadPage(port, slot, block * mcdi->blocksize + page, mcman_rawpage);
			if (r == sceMcResNoFormat) {
				mcdi->bad_block_list[bad_blocks] = block;
				bad_blocks++;
				break;
			}
			if (r != sceMcResSucceed)
				return r;

			if (!(mcdi->cardflags & CF_USE_ECC)) {
				for (i = 0; i < mcdi->pagesize; i++) {
					if (mcman_rawpage[i] == stuck_byte)
						err_cnt++;
					if (err_cnt >= err_limit) {
						mcdi->bad_block_list[bad_blocks] = block;
						bad_blocks++;
						goto next_block;
					}
				}
			}
		}
next_block:;
	}

	return sceMcResSucceed;
}

/* reads the superblock of a card and checks its file system */
int mcman_setdevinfos(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McFsEntry *pfse;
	int r, major, minor;
	int allocatable_clusters, cluster_cnt, cluster, i;

	mcman_wmemset(mcdi, sizeof(MCDevInfo), 0);

	if (mcman_setdevspec(port, slot) != sceMcResSucceed)
		return -49;

	r = McReadPage(port, slot, 0, mcman_rawpage);
	if (r == sceMcResNoFormat)
		return sceMcResNoFormat;
	if (r != sceMcResSucceed)
		return -48;

	if (strncmp(SUPERBLOCK_MAGIC, mcman_rawpage, sizeof(mcdi->magic)) != 0)
		return sceMcResNoFormat;

	/* reject format 1.0 */
	major = mcman_rawpage[sizeof(mcdi->magic)] - '0';
	minor = mcman_rawpage[sizeof(mcdi->magic) + 2] - '0';
	if (major == 1 && minor == 0)
		return sceMcResNoFormat;

	memcpy(mcdi, mcman_rawpage, MC_SUPERBLOCK_SIZE);

	if (mcman_checkBackupBlocks(port, slot) != sceMcResSucceed)
		return -47;

	if (McReadDirEntry(port, slot, 0, 0, &pfse) != sceMcResSucceed)
		return -46;
	if (strcmp(pfse->name, ".") != 0)
		return sceMcResNoFormat;

	if (McReadDirEntry(port, slot, 0, 1, &pfse) != sceMcResSucceed)
		return -45;
	if (strcmp(pfse->name, "..") != 0)
		return sceMcResNoFormat;

	mcdi->cardform = MC_FORMATTED;
	mcdi->cardtype = sceMcTypePS2;

	/* the cards formatted as 1.1 leave the backup blocks to the file system */
	if (major == 1 && minor == 1) {
		if (mcdi->backup_block2 * mcdi->clusters_per_block == mcdi->alloc_end)
			mcdi->alloc_end = mcdi->backup_block2 * mcdi->clusters_per_block - mcdi->alloc_offset;
	}

	allocatable_clusters = MC_ALLOC_TARGET(mcdi->clusters_per_card);
	cluster_cnt = 0;
	cluster = mcdi->alloc_offset;
	while (cluster_cnt < allocatable_clusters) {
		if (cluster >= mcdi->alloc_end + mcdi->alloc_offset)
			break;

		if (cluster % mcdi->clusters_per_block == 0 || cluster == mcdi->alloc_offset) {
			r = 1;
			for (i = 0; i < MC_MAX_BAD_BLOCKS; i++) {
				if (mcdi->bad_block_list[i] == cluster / mcdi->clusters_per_block)
					r = 0;
			}
		}
		if (r == 1)
			cluster_cnt++;
		cluster++;
	}

	mcdi->max_allocatable_clusters = cluster - mcdi->alloc_offset;
	return sceMcResSucceed;
}

/*
 * Writes a new file system: the superblock, the indirect FAT and the FAT
 * after it, the root directory, and the two blocks at the end kept for the
 * backup of a block being written.
 */
int mcman_format2(int port, int slot)
{
	int r, i, j, cnt, first_clusters;
	int fat_length, ifc_length, allocatable_clusters, fat_entry;
	int major, minor, end;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *mce;

	/* format 1.2 keeps the saved list of bad blocks */
	if (mcdi->cardform > MC_FORMAT_UNKNOWN) {
		major = mcdi->version[0] - '0';
		minor = mcdi->version[2] - '0';
		if (major < 2 && minor < 2) {
			r = mcman_reportBadBlocks(port, slot);
			if (r != sceMcResSucceed && r != sceMcResNoFormat)
				return sceMcResChangedCard;
		}
	} else {
		r = mcman_reportBadBlocks(port, slot);
		if (r != sceMcResSucceed && r != sceMcResNoFormat)
			return sceMcResChangedCard;
	}

	memset(mcdi->magic, 0, sizeof(mcdi->magic) + sizeof(mcdi->version));
	strcpy(mcdi->magic, SUPERBLOCK_MAGIC);
	strcat(mcdi->magic, SUPERBLOCK_VERSION);

	/* the clusters of the first block */
	first_clusters = 8192 / mcdi->cluster_size;
	mcdi->cardform = MC_UNFORMATTED;

	mcman_wr_port = -1;
	mcman_wr_slot = -1;
	mcman_wr_block = -1;
	mcman_wr_result = -10;

	if (first_clusters <= 0)
		first_clusters = 1;

	for (i = 0; i < first_clusters; i++) {
		r = mcman_writecluster(port, slot, i, 1);
		if (r == 0)
			return sceMcResNoFormat;
		if (r != 1)
			return -40;
	}

	fat_length = (mcdi->clusters_per_card * sizeof(u_int) - 1) / mcdi->cluster_size + 1;
	ifc_length = (fat_length * sizeof(u_int) - 1) / mcdi->cluster_size + 1;
	if (ifc_length > MC_MAX_IFC_CLUSTERS) {
		ifc_length = MC_MAX_IFC_CLUSTERS;
		fat_length = mcdi->FATentries_per_cluster * MC_MAX_IFC_CLUSTERS;
	}

	/* the indirect FAT, on the first good clusters */
	for (j = 0; j < ifc_length; j++) {
		if (i >= mcdi->clusters_per_card)
			return sceMcResNoFormat;
		while (i < mcdi->clusters_per_card) {
			if (mcman_writecluster(port, slot, i, 1)
			    != 0) /* NOTE: bug: accepts negative errors as success. */
				break;
			i++;
		}
		if (i >= mcdi->clusters_per_card)
			return sceMcResNoFormat;

		mcdi->ifc_list[j] = i;
		i++;
	}

	/* the FAT, on the next ones */
	for (j = 0; j < fat_length; j++) {
		if (j % mcdi->FATentries_per_cluster == 0) {
			if (McReadCluster(port, slot, mcdi->ifc_list[j / mcdi->FATentries_per_cluster], &mce)
			    != sceMcResSucceed)
				return -42;
			mce->wr_flag = 1;
		}

		if (i >= mcdi->clusters_per_card)
			return sceMcResNoFormat;
		while (i < mcdi->clusters_per_card) {
			r = mcman_writecluster(port, slot, i, 1);
			if (r == 1)
				break;
			if (r < 0)
				return -43;
			i++;
		}
		if (i >= mcdi->clusters_per_card)
			return sceMcResNoFormat;

		((u_int *)mce->cl_data)[j % mcdi->FATentries_per_cluster] = i;
		i++;
	}

	/* the backup blocks, the last two good ones */
	mcdi->backup_block1 = 0;
	mcdi->backup_block2 = 0;
	for (j = mcdi->clusters_per_card / mcdi->clusters_per_block - 1; j != 0; j--) {
		r = mcman_writecluster(port, slot, j * mcdi->clusters_per_block, 1);
		if (r < 0)
			return -44;

		if (r != 0) {
			if (mcdi->backup_block1 == 0) {
				mcdi->backup_block1 = j;
			} else if (mcdi->backup_block2 == 0) {
				mcdi->backup_block2 = j;
				break;
			}
		}
	}

	if (McEraseBlock(port, slot, mcdi->backup_block2, NULL, NULL) != sceMcResSucceed)
		return -45;

	/* the clusters up to the backup blocks: free, or bad */
	allocatable_clusters = MC_ALLOC_TARGET(mcdi->clusters_per_card);
	end = j * mcdi->clusters_per_block;
	for (cnt = 0; i < end; i++) {
		r = mcman_writecluster(port, slot, i, 0);
		if (r == 1) {
			if (cnt == 0) {
				mcdi->alloc_offset = i;
				mcdi->rootdir_cluster = 0;
				fat_entry = MC_FAT_END;
			} else {
				fat_entry = ~MC_FAT_INUSE;
			}
			cnt++;
			if (cnt == allocatable_clusters)
				mcdi->max_allocatable_clusters = i - mcdi->alloc_offset + 1;
		} else {
			if (r != 0)
				return -45;
			fat_entry = MC_FAT_BAD;
		}

		if (McSetFATentry(port, slot, i - mcdi->alloc_offset, fat_entry) != sceMcResSucceed)
			return -46;
	}

	mcdi->alloc_end = j * mcdi->clusters_per_block - mcdi->alloc_offset;
	if (mcdi->max_allocatable_clusters == 0)
		mcdi->max_allocatable_clusters = end;

	if (cnt < mcdi->clusters_per_block)
		return sceMcResNoFormat;

	/* the superblock */
	for (j = 0; j < sizeof(MCDevInfo); j += MCMAN_CLUSTERSIZE) {
		if (McReadCluster(port, slot, j / MCMAN_CLUSTERSIZE, &mce) != sceMcResSucceed)
			return -48;
		mce->wr_flag = 1;
		memcpy(mce->cl_data, (u_char *)mcdi + j, MIN(sizeof(MCDevInfo) - j, MCMAN_CLUSTERSIZE));
	}

	mcdi->cwd_fsindex = 0;
	mcdi->free_search_start = 0;
	mcdi->unknown5 = mcdi->freeclusters = -1;
	mcdi->cwd_cluster = mcdi->rootdir_cluster;

	if (McCreateDirentry(port, slot, 0, 0, 0, NULL) != sceMcResSucceed)
		return -49;

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	mcdi->cardform = MC_FORMATTED;
	return sceMcResSucceed;
}

/*
 * Starts the directory at cluster: its entries "." and "..", the second taking
 * the creation time of the parent's ".". A root directory is its own parent.
 */
int McCreateDirentry(int port, int slot, int parent_cluster, int num_entries, int cluster, const sceMcStDateTime *ctime)
{
	McCacheEntry *mce;
	McFsEntry *mfe, *pfse;
	int r;

	r = McReadCluster(port, slot, cluster + mcman_devinfos[port][slot].alloc_offset, &mce);
	if (r != sceMcResSucceed)
		return r;

	mcman_wmemset(mce->cl_data, MCMAN_CLUSTERSIZE, 0);

	mfe = (McFsEntry *)mce->cl_data;
	mfe->mode = MC_DIR_MODE;
	if (ctime != NULL)
		mfe->created = *ctime;
	else
		mcman_getmcrtime(&mfe->created);
	memcpy(&mfe->modified, &mfe->created, sizeof(sceMcStDateTime));
	mfe->length = 0;
	mfe->dir_entry = num_entries;
	mfe->cluster = parent_cluster;
	strcpy(mfe->name, ".");

	if (parent_cluster == 0 && num_entries == 0) {
		mfe[1].created = mfe->created;
		mfe->length = 2;
		mfe++;
		mfe->mode = MC_ROOTPARENT_MODE;
		mfe->dir_entry = 0;
		mfe->cluster = 0;
	} else {
		McReadDirEntry(port, slot, parent_cluster, 0, &pfse); /* NOTE: bug: ignores read errors. */
		mfe[1].created = pfse->created;
		mfe++;
		mfe->mode = MC_DIR_MODE;
		mfe->dir_entry = pfse->dir_entry;
		mfe->cluster = pfse->cluster;
	}

	memcpy(&mfe->modified, &mfe->created, sizeof(sceMcStDateTime));
	mfe->length = 0;
	strcpy(mfe->name, "..");

	mce->wr_flag = 1;
	return sceMcResSucceed;
}

/* the cluster of the position of a file */
int mcman_fatRseek(int fd)
{
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	int port = fh->port;
	int slot = fh->slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int entries_to_read, fat_index, r;
	int fat_entry;

	entries_to_read = fh->position / mcdi->cluster_size;
	if (entries_to_read >= fh->clust_offset) {
		/* on from the cluster of the last seek */
		fat_index = fh->clink;
		entries_to_read -= fh->clust_offset;
	} else {
		fat_index = fh->freeclink;
	}

	if (fat_index < 0)
		return sceMcResFullDevice;

	while (entries_to_read != 0) {
		r = McGetFATentry(port, slot, fat_index, &fat_entry);
		if (r != sceMcResSucceed)
			return r;

		fat_index = fat_entry;
		if (fat_index >= MC_FAT_END)
			return sceMcResFullDevice;

		entries_to_read--;
		fh->clust_offset = fh->position / mcdi->cluster_size - entries_to_read;
		fat_index &= ~MC_FAT_INUSE;
		fh->clink = fat_index;
	}

	return fat_index + mcdi->alloc_offset;
}

/* the cluster of the position of a file being written, given clusters up to it */
int mcman_fatWseek(int fd)
{
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	int port = fh->port;
	int slot = fh->slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *mce;
	int entries_to_write, fat_index, r;
	int fat_entry;

	entries_to_write = fh->position / mcdi->cluster_size;

	if (fh->freeclink >= 0 && fh->clust_offset != 0 && entries_to_write >= fh->clust_offset) {
		/* on from the cluster of the last seek */
		fat_index = fh->clink;
		entries_to_write -= fh->clust_offset;
	} else {
		fat_index = fh->freeclink;
		if (fat_index < 0) {
			/* the first cluster of an empty file */
			fat_index = mcman_findfree2(port, slot, 1);
			if (fat_index < 0)
				return fat_index;

			mcman_get1stcacheEntp(); /* redundant as written */
			fh->freeclink = fat_index;

			r = mcman_close2(fd);
			if (r != sceMcResSucceed)
				return r;

			McFlushCache(port, slot); /* NOTE: bug: ignores flush errors. */
		}
	}

	while (entries_to_write != 0) {
		r = McGetFATentry(port, slot, fat_index, &fat_entry);
		if (r != sceMcResSucceed)
			return r;

		if (fat_entry >= MC_FAT_END) {
			fat_entry = mcman_findfree2(port, slot, 1);
			if (fat_entry < 0)
				return fat_entry;
			fat_entry |= MC_FAT_INUSE;

			mce = mcman_get1stcacheEntp();

			r = McSetFATentry(port, slot, fat_index, fat_entry);
			if (r != sceMcResSucceed)
				return r;

			mcman_addcacheentry(mce);
		}

		entries_to_write--;
		fat_index = fat_entry & ~MC_FAT_INUSE;
	}

	fh->clust_offset = fh->position / mcdi->cluster_size;
	fh->clink = fat_index;

	return sceMcResSucceed;
}

/*
 * With reserve, takes the first free cluster and gives its index; without,
 * counts the free clusters.
 */
int mcman_findfree2(int port, int slot, int reserve)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *indirect_entry, *fat_entry;
	int *fat, *indirect;
	int fat_index, indirect_index, free_count, r;

	free_count = 0;

	for (fat_index = mcdi->free_search_start; fat_index < mcdi->max_allocatable_clusters; fat_index++) {
		indirect_index = fat_index / mcdi->FATentries_per_cluster;

		if (fat_index % mcdi->FATentries_per_cluster == 0 || fat_index == mcdi->free_search_start) {
			r = McReadCluster(port, slot, mcdi->ifc_list[indirect_index / mcdi->FATentries_per_cluster],
			    &indirect_entry);
			if (r != sceMcResSucceed)
				return r;
		}

		if (fat_index % mcdi->FATentries_per_cluster == 0 || fat_index == mcdi->free_search_start) {
			indirect = (int *)indirect_entry->cl_data;
			r = McReadCluster(port, slot, indirect[indirect_index % mcdi->FATentries_per_cluster],
			    &fat_entry);
			if (r != sceMcResSucceed)
				return r;
		}

		fat = (int *)fat_entry->cl_data;
		if (fat[fat_index % mcdi->FATentries_per_cluster] >= 0) {
			if ((fat_index + mcdi->alloc_offset) / mcdi->clusters_per_block != mcman_replacement.block) {
				if (reserve) {
					fat[fat_index % mcdi->FATentries_per_cluster] = MC_FAT_END;
					fat_entry->wr_flag = 1;
					mcdi->free_search_start = fat_index;
					mcdi->freeclusters--;
					return fat_index;
				}
				free_count++;
			}
		}
	}

	if (!reserve) {
		mcdi->freeclusters = free_count;
		if (free_count)
			return free_count;
	}
	return sceMcResFullDevice;
}

/* the next entry of an open directory; 1 with it, 0 at the end */
int mcman_dread2(int fd, struct dirent *dirent)
{
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	McFsEntry *fse;
	int r;

	if (fh->position >= fh->filesize)
		return sceMcResSucceed;

	do {
		r = McReadDirEntry(port, slot, fh->freeclink, fh->position, &fse);
		if (r != sceMcResSucceed)
			return r;

		if (fse->mode & sceMcFileAttrExists)
			break;

		fh->position++;
	} while (fh->position < fh->filesize);

	if (fh->position >= fh->filesize)
		return sceMcResSucceed;

	fh->position++;
	mcman_wmemset(dirent, sizeof(struct dirent), 0);
	strcpy(dirent->d_name, fse->name);
	dirent->d_name[sizeof(fse->name)] = 0;

	if (fse->mode & sceMcFileAttrReadable)
		dirent->d_stat.st_mode |= SCE_STM_R;
	if (fse->mode & sceMcFileAttrWriteable)
		dirent->d_stat.st_mode |= SCE_STM_W;
	if (fse->mode & sceMcFileAttrExecutable)
		dirent->d_stat.st_mode |= SCE_STM_X;
	if (fse->mode & sceMcFileAttrPS1)
		dirent->d_stat.st_mode |= sceMcFileAttrPS1;
	if (fse->mode & sceMcFileAttrPDAExec)
		dirent->d_stat.st_mode |= sceMcFileAttrPDAExec;
	if (fse->mode & sceMcFileAttrDupProhibit)
		dirent->d_stat.st_mode |= SCE_STM_C;
	if (fse->mode & sceMcFileAttrSubdir)
		dirent->d_stat.st_mode |= SCE_STM_D;
	else
		dirent->d_stat.st_mode |= SCE_STM_F;

	dirent->d_stat.st_attr = fse->attr;
	dirent->d_stat.st_size = fse->length;
	memcpy(dirent->d_stat.st_ctime, &fse->created, sizeof(sceMcStDateTime));
	memcpy(dirent->d_stat.st_mtime, &fse->modified, sizeof(sceMcStDateTime));

	return 1;
}

int mcman_getstat2(int port, int slot, const u_char *filename, struct stat *stat)
{
	McFsEntry *fse;
	int r;

	r = mcman_cachedirentry(port, slot, filename, NULL, &fse, 1);
	if (r != sceMcResSucceed)
		return r;

	mcman_wmemset(stat, sizeof(struct stat), 0);

	if (fse->mode & sceMcFileAttrReadable)
		stat->st_mode |= SCE_STM_R;
	if (fse->mode & sceMcFileAttrWriteable)
		stat->st_mode |= SCE_STM_W;
	if (fse->mode & sceMcFileAttrExecutable)
		stat->st_mode |= SCE_STM_X;
	if (fse->mode & sceMcFileAttrPS1)
		stat->st_mode |= sceMcFileAttrPS1;
	if (fse->mode & sceMcFileAttrPDAExec)
		stat->st_mode |= sceMcFileAttrPDAExec;
	if (fse->mode & sceMcFileAttrDupProhibit)
		stat->st_mode |= SCE_STM_C;
	if (fse->mode & sceMcFileAttrSubdir)
		stat->st_mode |= SCE_STM_D;
	else
		stat->st_mode |= SCE_STM_F;

	stat->st_attr = fse->attr;
	if (!(fse->mode & sceMcFileAttrSubdir))
		stat->st_size = fse->length;
	memcpy(stat->st_ctime, &fse->created, sizeof(sceMcStDateTime));
	memcpy(stat->st_mtime, &fse->modified, sizeof(sceMcStDateTime));

	return sceMcResSucceed;
}

/* changes the entry of filename: what flags says, taken from info */
int mcman_setinfo2(int port, int slot, const u_char *filename, sceMcTblGetDir *info, int flags)
{
	McFsEntry mfe;
	McCacheDir dirInfo;
	McFsEntry *fse;
	int r, fmode;

	r = mcman_cachedirentry(port, slot, filename, &dirInfo, &fse, 1); /* NOTE: bug: maxent is uninitialized. */
	if (r == MC_PATH_HIDDEN)
		return sceMcResDeniedPermit;
	if (r > 0)
		return sceMcResNoEntry;
	if (r != sceMcResSucceed)
		return r;

	/* "." and ".." of the root directory */
	if (dirInfo.cluster == 0 && dirInfo.fsindex < 2)
		return sceMcResDeniedPermit;

	if (flags & MC_INFO_NAME) {
		/* a new name: not taken in the directory */
		if (strcmp(".", info->EntryName) == 0 || strcmp("..", info->EntryName) == 0)
			return sceMcResNoEntry;
		if (info->EntryName[0] == 0 || mcman_chrpos(info->EntryName, '/') >= 0)
			return sceMcResNoEntry;
		if (dirInfo.fsindex < 2 || !mcman_checkpath(info->EntryName))
			return sceMcResNoEntry;

		r = McReadDirEntry(port, slot, dirInfo.cluster, 0, &fse);
		if (r != sceMcResSucceed)
			return r;
		r = McReadDirEntry(port, slot, fse->cluster, fse->dir_entry, &fse);
		if (r != sceMcResSucceed)
			return r;
		mfe = *fse;

		r = mcman_getdirinfo(port, slot, &mfe, info->EntryName, NULL, 1);
		switch (r) {
		case MC_ENTRY_FOUND:
			return sceMcResNoEntry;
		case MC_ENTRY_MISSING:
			break;
		case MC_ENTRY_HIDDEN:
			return sceMcResDeniedPermit;
		default:
			return r;
		}
	}

	r = McReadDirEntry(port, slot, dirInfo.cluster, dirInfo.fsindex, &fse);
	if (r != sceMcResSucceed)
		return r;

	Mc1stCacheEntSetWrFlagOff();

	if (flags & MC_INFO_RESERVE2)
		fse->attr = info->Reserve2;

	if ((flags & sceMcFileInfoAttr) && (fse->mode & sceMcFileAttrSubdir)) {
		fmode = ~(sceMcFileAttrExists | sceMcFileAttrSubdir | sceMcFileAttrFile);
		if (!PS1CardFlag)
			fmode = MC_SETINFO_MODE;
		fse->mode = (fse->mode & ~fmode) | (info->AttrFile & fmode);
	}

	if ((flags & MC_INFO_MODE) && (fse->mode & sceMcFileAttrSubdir)) {
		if (PS1CardFlag)
			fmode = ~(sceMcFileAttrExists | sceMcFileAttrSubdir | sceMcFileAttrFile);
		else
			fmode = MC_SETINFO_MODE;
		fse->mode = (fse->mode & ~fmode) | (info->AttrFile & fmode);
	}

	if (flags & sceMcFileInfoCreate)
		memcpy(&fse->created, &info->_Create, sizeof(sceMcStDateTime));
	if (flags & sceMcFileInfoModify)
		memcpy(&fse->modified, &info->_Modify, sizeof(sceMcStDateTime));

	if (flags & MC_INFO_NAME) {
		strncpy(fse->name, info->EntryName, sizeof(fse->name));
		fse->name[sizeof(fse->name) - 1] = 0;
	}

	return sceMcResSucceed;
}

int mcman_read2(int fd, void *buffer, int nbyte)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McCacheEntry *mce;
	int r, rpos, size, offset, temp;

	if (fh->position >= fh->filesize)
		return 0;

	temp = fh->filesize - fh->position;
	if (nbyte < temp)
		temp = nbyte;
	nbyte = temp;

	rpos = 0;
	while (nbyte) {
		offset = fh->position % mcdi->cluster_size;
		temp = mcdi->cluster_size - offset;
		if (temp < nbyte)
			size = temp;
		else
			size = nbyte;

		r = mcman_fatRseek(fd);
		if (r <= 0)
			return r;

		r = McReadCluster(port, slot, r, &mce);
		if (r != sceMcResSucceed)
			return r;

		memcpy((u_char *)buffer + rpos, mce->cl_data + offset, size);
		rpos += size;
		mce->rd_flag = 1;
		nbyte -= size;
		fh->position += size;
	}

	return rpos;
}

int mcman_write2(int fd, void *buffer, int nbyte)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McCacheEntry *mce;
	int r, cluster, wpos, size, offset;

	/* the entry says the file is being written until it is closed */
	if (nbyte) {
		if (fh->entry_dirty == 0) {
			fh->entry_dirty = 1;
			r = mcman_close2(fd);
			if (r != sceMcResSucceed)
				return r;
			r = McFlushCache(fh->port, fh->slot);
			if (r != sceMcResSucceed)
				return r;
		}
	}

	wpos = 0;
	while (nbyte) {
		cluster = mcman_fatRseek(fd);
		if (cluster == sceMcResFullDevice) {
			/* past the clusters of the file: add one */
			r = mcman_fatWseek(fd);
			if (r == cluster) {
				McFlushCache(port, slot);
				return sceMcResFullDevice;
			}
			if (r != sceMcResSucceed)
				return r;
			cluster = mcman_fatRseek(fd);
		} else if (cluster < 0) {
			return cluster;
		}

		r = McReadCluster(port, slot, cluster, &mce);
		if (r != sceMcResSucceed)
			return r;
		mce->rd_flag = 1;

		offset = fh->position % mcdi->cluster_size;
		r = mcdi->cluster_size - offset;
		if (r < nbyte)
			size = r;
		else
			size = nbyte;

		memcpy(mce->cl_data + offset, (u_char *)buffer + wpos, size);
		mce->wr_flag = 1;

		fh->position += size;
		r = fh->position;
		if (r < fh->filesize)
			r = fh->filesize;
		fh->filesize = r;

		nbyte -= size;
		wpos += size;
	}

	r = mcman_close2(fd);
	if (r != sceMcResSucceed)
		return r;

	return wpos;
}

/* writes the size and first cluster of an open file to its entry, and the time to its directory's */
int mcman_close2(int fd)
{
	int port = mcman_fdtable[fd].port;
	int slot = mcman_fdtable[fd].slot;
	MC_FHANDLE *fh = &mcman_fdtable[fd];
	McFsEntry *fse1, *fse2;
	int r;

	r = McReadDirEntry(port, slot, fh->cluster, fh->fsindex, &fse1);
	if (r != sceMcResSucceed)
		return -31;

	/* not written yet, or closed after a write */
	if (fh->entry_dirty == 0)
		fse1->mode |= sceMcFileAttrClosed;
	else
		fse1->mode &= ~sceMcFileAttrClosed;

	mcman_getmcrtime(&fse1->modified);
	fse1->cluster = fh->freeclink;
	fse1->length = fh->filesize;
	Mc1stCacheEntSetWrFlagOff();

	memcpy(&mcman_dircache[0].modified, &fse1->modified, sizeof(sceMcStDateTime));

	r = McReadDirEntry(port, slot, fh->parent_cluster, fh->parent_fsindex, &fse2);
	if (r != sceMcResSucceed)
		return r;

	memcpy(&fse2->modified, &mcman_dircache[0].modified, sizeof(sceMcStDateTime));
	Mc1stCacheEntSetWrFlagOff();

	return sceMcResSucceed;
}

/* the free entries of a directory */
int mcman_getentspace(int port, int slot, const u_char *dirname)
{
	McFsEntry mfe;
	McCacheDir cacheDir;
	McFsEntry *fse;
	int r, i, entspace;

	r = mcman_cachedirentry(port, slot, dirname, &cacheDir, &fse, 1); /* NOTE: bug: maxent is uninitialized. */
	if (r > 0)
		return sceMcResNoEntry;
	if (r < 0)
		return r;

	mfe = *fse;
	entspace = mfe.length & 1;

	for (i = 0; i < mfe.length; i++) {
		r = McReadDirEntry(port, slot, mfe.cluster, i, &fse);
		if (r != sceMcResSucceed)
			return r;
		if (!(fse->mode & sceMcFileAttrExists))
			entspace++;
	}

	return entspace;
}

/*
 * Finds the entry of filename, from the current directory or from the root:
 * MC_PATH_NEW means only the last component is missing. In that case
 * pcacheDir identifies its parent and, when requested, a free slot.
 */
int mcman_cachedirentry(int port, int slot, const u_char *filename, McCacheDir *pcacheDir, McFsEntry **pfse,
    int match_in_use)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheDir dir, cacheDir;
	McFsEntry *fse;
	int r, len;

	if (pcacheDir == NULL) {
		pcacheDir = &cacheDir;
		cacheDir.maxent = -1;
	}

	if (*filename == '/') {
		filename++;
		dir.cluster = 0;
		dir.fsindex = 0;
	} else {
		dir.cluster = mcdi->cwd_cluster;
		dir.fsindex = mcdi->cwd_fsindex;
	}

	r = McReadDirEntry(port, slot, dir.cluster, dir.fsindex, &fse);
	if (r != sceMcResSucceed)
		return r;

	if (*filename == 0) {
		/* the directory itself */
		if (!(fse->mode & sceMcFileAttrExists))
			return MC_PATH_MISSING;
		if ((fse->mode & sceMcFileAttrHidden) && !PS1CardFlag)
			return MC_PATH_HIDDEN;

		if (pcacheDir != NULL) { /* redundant as written */
			mcman_dircache[1] = *fse;
			r = mcman_getdirinfo(port, slot, &mcman_dircache[1], ".", pcacheDir, match_in_use);
			if (r < 0)
				return r;

			McReadDirEntry(port, slot, pcacheDir->cluster, pcacheDir->fsindex,
			    pfse); /* NOTE: bug: ignores read errors. */
			if (r > 0)
				return MC_PATH_MISSING;
			return r;
		}

		*pfse = fse;
		return MC_PATH_FOUND;
	}

	do {
		if ((fse->mode & (sceMcFileAttrReadable | sceMcFileAttrExecutable))
		        != (sceMcFileAttrReadable | sceMcFileAttrExecutable)
		    && !PS1CardFlag)
			return sceMcResDeniedPermit;

		len = mcman_chrpos(filename, '/'); /* redundant as written */
		if (len < 0)
			len = strlen(filename);

		mcman_dircache[1] = *fse;
		r = mcman_getdirinfo(port, slot, &mcman_dircache[1], filename, pcacheDir, match_in_use);
		if (r < 0)
			return r;

		if (r > 0) {
			if (mcman_chrpos(filename, '/') >= 0)
				return MC_PATH_MISSING;

			pcacheDir->cluster = dir.cluster;
			pcacheDir->fsindex = dir.fsindex;
			if (r == MC_ENTRY_MISSING)
				return MC_PATH_NEW;
			return MC_PATH_HIDDEN;
		}

		len = mcman_chrpos(filename, '/');
		if (len >= 0 && filename[len + 1] != 0) {
			filename += mcman_chrpos(filename, '/') + 1;
			dir.cluster = pcacheDir->cluster;
			dir.fsindex = pcacheDir->fsindex;

			McReadDirEntry(port, slot, pcacheDir->cluster, pcacheDir->fsindex,
			    &fse); /* NOTE: bug: ignores read errors. */
			if (!(fse->mode & sceMcFileAttrSubdir))
				return MC_PATH_MISSING;
		} else {
			McReadDirEntry(port, slot, pcacheDir->cluster, pcacheDir->fsindex,
			    pfse); /* NOTE: bug: ignores read errors. */
			return MC_PATH_FOUND;
		}
	} while (*filename != 0);

	return MC_PATH_FOUND;
}

/*
 * Looks for the first part of filename in the directory pfse, ".." and "."
 * included. MC_DOT_HIDDEN distinguishes a hidden dot entry when no
 * free entry was requested.
 * With pcd, record its location and, when pcd->maxent >= 0, the first free entry.
 */
int mcman_getdirinfo(int port, int slot, McFsEntry *pfse, const u_char *filename, McCacheDir *pcd, int match_in_use)
{
	McFsEntry *fse;
	int r, i, pos;
	enum {
		NO_MATCH,
		VISIBLE_MATCH,
		HIDDEN_MATCH
	} match;

	pos = mcman_chrpos(filename, '/');
	if (pos < 0)
		pos = strlen(filename);

	match = NO_MATCH;
	if (pos == 2 && strncmp(filename, "..", 2) == 0) {
		r = McReadDirEntry(port, slot, pfse->cluster, 0, &fse);
		if (r != sceMcResSucceed)
			return r;
		r = McReadDirEntry(port, slot, fse->cluster, 0, &fse);
		if (r != sceMcResSucceed)
			return r;

		if (pcd != NULL) {
			pcd->cluster = fse->cluster;
			pcd->fsindex = fse->dir_entry;
		}

		r = McReadDirEntry(port, slot, fse->cluster, fse->dir_entry, &fse);
		if (r != sceMcResSucceed)
			return r;
		*pfse = *fse;

		if ((fse->mode & sceMcFileAttrHidden) && !PS1CardFlag) {
			match = HIDDEN_MATCH;
			if (pcd == NULL || pcd->maxent < 0)
				return MC_DOT_HIDDEN;
		} else {
			match = VISIBLE_MATCH;
			if (pcd == NULL || pcd->maxent < 0)
				return MC_ENTRY_FOUND;
		}
	} else if (pos == 1 && strncmp(filename, ".", 1) == 0) {
		r = McReadDirEntry(port, slot, pfse->cluster, 0, &fse);
		if (r != sceMcResSucceed)
			return r;

		if (pcd != NULL) {
			pcd->cluster = fse->cluster;
			pcd->fsindex = fse->dir_entry;
		}

		if ((fse->mode & sceMcFileAttrHidden) && !PS1CardFlag) {
			match = HIDDEN_MATCH;
			if (pcd == NULL || pcd->maxent < 0)
				return MC_DOT_HIDDEN;
		} else {
			match = VISIBLE_MATCH;
			if (pcd == NULL || pcd->maxent < 0)
				return MC_ENTRY_FOUND;
		}
	}

	if (pcd != NULL && pcd->maxent >= 0)
		pcd->maxent = pfse->length;

	for (i = 0; i < pfse->length; i++) {
		r = McReadDirEntry(port, slot, pfse->cluster, i, &fse);
		if (r != sceMcResSucceed)
			return r;

		if (!(fse->mode & sceMcFileAttrExists) && pcd != NULL && i < pcd->maxent)
			pcd->maxent = i;

		/* the entries in use, or the free ones */
		if (match_in_use) {
			if (!(fse->mode & sceMcFileAttrExists))
				continue;
		} else {
			if (fse->mode & sceMcFileAttrExists)
				continue;
		}

		if (match != NO_MATCH)
			continue;

		/* A matching suffix can lead to two full comparisons. */
		if ((pos >= 11 && strncmp(&filename[10], &fse->name[10], pos - 10) == 0 /* redundant as written */
		        && strncmp(filename, fse->name, MAX(pos, strlen(fse->name))) == 0)
		    || strncmp(filename, fse->name, MAX(pos, strlen(fse->name))) == 0) {
			match = VISIBLE_MATCH;
			if ((fse->mode & sceMcFileAttrHidden) && !PS1CardFlag)
				match = HIDDEN_MATCH;

			if (pcd == NULL)
				break;

			pcd->cluster = pfse->cluster;
			pcd->fsindex = i;
			if (pcd->maxent < 0)
				break;
		}
	}

	if (match == HIDDEN_MATCH)
		return MC_ENTRY_HIDDEN;
	return !match;
}

#define MC_MAX_SUBDIR_ENTRIES 20

/*
 * Opens filename: an entry there, or with sceMcFileCreateFile or
 * sceMcFileCreateDir a new one, in the first free entry of its directory or
 * past its end; a directory is created and not opened.
 */
int mcman_open2(int port, int slot, const u_char *filename, u_int flags)
{
	McCacheDir cacheDir;
	McFsEntry *fse1, *fse2;
	int fat_entry;
	MC_FHANDLE *fh;
	MCDevInfo *mcdi;
	McCacheEntry *mce;
	int fd, i, r, pos, rdflag, wrflag, fat_index;

	if (flags & sceMcFileCreateFile)
		flags |= sceMcFileAttrWriteable;

	if (filename[0] == 0 || !mcman_checkpath(filename))
		return sceMcResNoEntry;

	for (fd = 0; fd < MCMAN_MAXFD; fd++) {
		if (mcman_fdtable[fd].status == 0)
			break;
	}
	if (fd == MCMAN_MAXFD)
		return sceMcResUpLimitHandle;

	fh = &mcman_fdtable[fd];
	mcdi = &mcman_devinfos[port][slot];
	mcman_wmemset(fh, sizeof(MC_FHANDLE), 0);

	/* the first free entry, needed for a new one */
	cacheDir.maxent = 0;
	if (!(flags & (sceMcFileCreateFile | sceMcFileCreateDir)))
		cacheDir.maxent = -1;

	fse1 = NULL;
	r = mcman_cachedirentry(port, slot, filename, &cacheDir, &fse1, 1);
	if (r < 0)
		return r;

	if (fse1 != NULL)
		mcman_dircache[2] = *fse1;
	if (flags == 0 && !(fse1->mode & sceMcFileAttrExists)) /* NOTE: bug: fse1 may be null. */
		r = MC_PATH_NEW;

	if (r == MC_PATH_MISSING)
		return sceMcResNoEntry;
	if (r == MC_PATH_HIDDEN)
		return sceMcResDeniedPermit;
	if (r == MC_PATH_FOUND) {
		if (flags & sceMcFileCreateDir)
			return sceMcResNoEntry;
	} else if (flags & sceMcFileCreateDir) {
		if (cacheDir.cluster != mcdi->rootdir_cluster || cacheDir.fsindex != 0)
			return sceMcResDeniedPermit;
	}
	if ((flags & (sceMcFileCreateDir | sceMcFileCreateFile)) && r != MC_PATH_FOUND
	    && cacheDir.maxent >= MC_MAX_SUBDIR_ENTRIES && cacheDir.cluster != mcdi->rootdir_cluster)
		return sceMcResDeniedPermit;
	if (r == MC_PATH_NEW && !(flags & (sceMcFileCreateFile | sceMcFileCreateDir)))
		return sceMcResNoEntry;

	rdflag = flags & sceMcFileAttrReadable;
	wrflag = flags & sceMcFileAttrWriteable;
	fh->freeclink = -1;
	fh->clink = -1;
	fh->clust_offset = 0;
	fh->filesize = 0;
	fh->position = 0;
	fh->port = port;
	fh->slot = slot;
	fh->entry_dirty = 0;
	fh->rdflag = rdflag;
	fh->wrflag = wrflag;
	fh->unknown1 = 0;
	fh->cluster = cacheDir.cluster;
	fh->fsindex = cacheDir.fsindex;

	if (r == MC_PATH_FOUND) {
		/* the entry is there */
		if (!PS1CardFlag && wrflag && !(mcman_dircache[2].mode & sceMcFileAttrWriteable))
			return sceMcResDeniedPermit;
		if (!PS1CardFlag && (flags & sceMcFileAttrReadable)
		    && !(mcman_dircache[2].mode & sceMcFileAttrReadable))
			return sceMcResDeniedPermit;

		r = McReadDirEntry(port, slot, cacheDir.cluster, 0, &fse2);
		if (r != sceMcResSucceed)
			return r;
		fh->parent_cluster = fse2->cluster;
		fh->parent_fsindex = fse2->dir_entry;

		if ((mcman_dircache[2].mode & sceMcFileAttrSubdir) && !PS1CardFlag) {
			/* a directory, for dread */
			if (!(mcman_dircache[2].mode & sceMcFileAttrReadable)
			    || !(mcman_dircache[2].mode & sceMcFileAttrExecutable))
				return sceMcResDeniedPermit;

			fh->freeclink = mcman_dircache[2].cluster;
			fh->filesize = mcman_dircache[2].length;
			fh->clink = fh->freeclink;
			fh->rdflag = 0;
			fh->wrflag = 0;
			fh->unknown1 = 0;
			fh->drdflag = 1;
			fh->status = 1;
			return fd;
		}

		/* one writer at a time */
		if (flags & sceMcFileAttrWriteable) {
			for (i = 0; i < MCMAN_MAXFD; i++) {
				if (mcman_fdtable[i].status && mcman_fdtable[i].port == port
				    && mcman_fdtable[i].slot == slot && mcman_fdtable[i].cluster == cacheDir.cluster
				    && mcman_fdtable[i].fsindex == cacheDir.fsindex && mcman_fdtable[i].wrflag)
					return sceMcResDeniedPermit;
			}
		}

		if (flags & sceMcFileCreateFile) {
			/* created again: the old entry goes */
			r = McSetDirEntryState(port, slot, cacheDir.cluster, cacheDir.fsindex, 0);
			McFlushCache(port, slot); /* NOTE: bug: ignores flush errors. */
			if (r != sceMcResSucceed)
				return -43;

			if (cacheDir.maxent > cacheDir.fsindex)
				cacheDir.maxent = cacheDir.fsindex;
		} else {
			fh->freeclink = mcman_dircache[2].cluster;
			fh->filesize = mcman_dircache[2].length;
			fh->clink = fh->freeclink;

			/* each as asked for and as the attributes allow */
			fh->rdflag = fh->rdflag && (mcman_dircache[2].mode & sceMcFileAttrReadable);
			fh->wrflag = fh->wrflag && (mcman_dircache[2].mode & sceMcFileAttrWriteable);

			fh->status = 1;
			return fd;
		}
	} else {
		fh->parent_cluster = cacheDir.cluster;
		fh->parent_fsindex = cacheDir.fsindex;
	}

	r = McReadDirEntry(port, slot, fh->parent_cluster, fh->parent_fsindex, &fse1);
	if (r != sceMcResSucceed)
		return r;
	mcman_dircache[3] = *fse1;

	i = -1;
	if (mcman_dircache[3].length == cacheDir.maxent) {
		/* no free entry: one more, and a cluster for it when the last is full */
		if (mcman_dircache[3].length % (mcdi->cluster_size / sizeof(McFsEntry)) == 0) {
			fat_index = mcman_dircache[3].cluster;
			i = mcman_dircache[3].length / (mcdi->cluster_size / sizeof(McFsEntry));
			if (fat_index == 0 && i >= 2) {
				/* the root directory: on from the cluster the FAT index gives */
				if (mcman_getFATindex(port, slot, i - 1) >= 0) {
					fat_index = mcman_getFATindex(port, slot, i - 1);
					i = 1;
				}
			}

			for (i--; i != -1; i--) {
				r = McGetFATentry(port, slot, fat_index, &fat_entry);
				if (r != sceMcResSucceed)
					return r;

				if (fat_entry >= MC_FAT_END) {
					fat_entry = mcman_findfree2(port, slot, 1);
					if (fat_entry < 0)
						return fat_entry;

					mce = mcman_get1stcacheEntp();
					fat_entry |= MC_FAT_INUSE;
					r = McSetFATentry(port, slot, fat_index, fat_entry);
					if (r != sceMcResSucceed)
						return r;
					mcman_addcacheentry(mce);
				}
				fat_index = fat_entry & ~MC_FAT_INUSE;
			}
		}

		r = McFlushCache(port, slot);
		if (r != sceMcResSucceed)
			return r;

		i = -1;
		mcman_dircache[3].length++;
	}

	/* the name of the new entry: after the last '/' */
	for (;;) {
		r = mcman_chrpos(filename + i + 1, '/');
		pos = i + 1;
		if (r < 0)
			break;
		i = pos + r;
	}
	filename += pos;

	fat_index = 0;
	if (flags & sceMcFileCreateDir) {
		fat_index = mcman_findfree2(port, slot, 1);
		if (fat_index < 0)
			return fat_index;
	}

	mce = mcman_get1stcacheEntp();

	mcman_getmcrtime(&mcman_dircache[3].modified);

	r = McReadDirEntry(port, slot, mcman_dircache[3].cluster, cacheDir.maxent, &fse2);
	if (r != sceMcResSucceed)
		return r;

	mcman_wmemset(fse2, sizeof(McFsEntry), 0);
	strncpy(fse2->name, filename, sizeof(fse2->name));
	memcpy(&fse2->created, &mcman_dircache[3].modified, sizeof(sceMcStDateTime));
	memcpy(&fse2->modified, &mcman_dircache[3].modified, sizeof(sceMcStDateTime));
	Mc1stCacheEntSetWrFlagOff();
	mcman_addcacheentry(mce);

	if (!PS1CardFlag)
		flags &= ~sceMcFileAttrHidden;

	if (flags & sceMcFileCreateDir) {
		fse2->mode = MC_DIR_MODE | (flags & sceMcFileAttrHidden);
		fse2->mode |= flags & (sceMcFileAttrPS1 | sceMcFileAttrPDAExec);
		fse2->length = 2;
		fse2->cluster = fat_index;

		if (McCreateDirentry(port, slot, mcman_dircache[3].cluster, cacheDir.maxent, fat_index, &fse2->created)
		    != sceMcResSucceed)
			return -46;

		r = McReadDirEntry(port, slot, fh->parent_cluster, fh->parent_fsindex, &fse1);
		if (r != sceMcResSucceed)
			return r;
		*fse1 = mcman_dircache[3];
		Mc1stCacheEntSetWrFlagOff();

		r = McFlushCache(port, slot);
		if (r != sceMcResSucceed)
			return r;
		return sceMcResSucceed;
	}

	fse2->mode = MC_FILE_MODE | (flags & sceMcFileAttrHidden);
	fse2->mode |= flags & (sceMcFileAttrPS1 | sceMcFileAttrPDAExec);
	fse2->cluster = -1;
	fh->cluster = mcman_dircache[3].cluster;
	fh->fsindex = cacheDir.maxent;

	r = McReadDirEntry(port, slot, fh->parent_cluster, fh->parent_fsindex, &fse1);
	if (r != sceMcResSucceed)
		return r;
	*fse1 = mcman_dircache[3];
	Mc1stCacheEntSetWrFlagOff();

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	fh->entry_dirty = 1;
	fh->status = 1;
	return fd;
}

/*
 * Makes newdir the current directory and writes its path, from the root, to
 * currentdir.
 */
int mcman_chdir(int port, int slot, const u_char *newdir, u_char *currentdir)
{
	McCacheDir cacheDir;
	McFsEntry *fse, *fse2;
	MCDevInfo *mcdi;
	int r, len, len2, cluster;

	if (!mcman_checkpath(newdir))
		return sceMcResNoEntry;

	mcdi = &mcman_devinfos[port][slot];

	cacheDir.maxent = -1;

	r = mcman_cachedirentry(port, slot, newdir, &cacheDir, &fse, 1);
	if (r < 0)
		return r;
	if (r == MC_PATH_NEW || r == MC_PATH_MISSING) /* NOTE: bug: MC_PATH_HIDDEN leaves fse unset. */
		return sceMcResNoEntry;

	mcdi->cwd_cluster = cacheDir.cluster;
	mcdi->cwd_fsindex = cacheDir.fsindex;
	cluster = cacheDir.cluster;

	if (strcmp(fse->name, "..") == 0) {
		r = McReadDirEntry(port, slot, fse->cluster, 0, &fse);
		if (r != sceMcResSucceed)
			return r;
	}

	if (strcmp(fse->name, ".") == 0) {
		mcdi->cwd_cluster = fse->cluster;
		mcdi->cwd_fsindex = fse->dir_entry;
		cluster = fse->cluster;
		r = McReadDirEntry(port, slot, cluster, fse->dir_entry, &fse);
		if (r != sceMcResSucceed)
			return r;
	}

	/* it must be a directory: its "." leads back to it */
	r = McReadDirEntry(port, slot, cluster, mcdi->cwd_fsindex, &fse2);
	if (r != sceMcResSucceed)
		return r;
	r = McReadDirEntry(port, slot, fse2->cluster, 0, &fse2);
	if (r != sceMcResSucceed)
		return r;
	if (mcdi->cwd_cluster != fse2->cluster
	    || mcdi->cwd_fsindex != fse2->dir_entry) /* NOTE: bug: leaves the new directory in effect. */
		return -6;

	/* the path, from the directory up to the root */
	currentdir[0] = 0;
	while (strcmp(fse->name, ".") != 0) {
		if (strlen(fse->name) < sizeof(fse->name))
			len = strlen(fse->name);
		else
			len = sizeof(fse->name);

		if (strlen(currentdir) != 0) {
			for (len2 = strlen(currentdir); len2 >= 0; len2--)
				currentdir[len2 + len + 1] = currentdir[len2];
			currentdir[len] = '/';
			strncpy(currentdir, fse->name, len);
		} else {
			strncpy(currentdir, fse->name, sizeof(fse->name));
			currentdir[sizeof(fse->name)] = 0;
		}

		r = McReadDirEntry(port, slot, cluster, 0, &fse);
		if (r != sceMcResSucceed)
			return r;
		cluster = fse->cluster;
		r = McReadDirEntry(port, slot, cluster, fse->dir_entry, &fse);
		if (r != sceMcResSucceed)
			return r;
	}

	len = strlen(fse->name); /* redundant as written */
	for (len2 = strlen(currentdir); len2 >= 0; len2--)
		currentdir[len2 + 1] = currentdir[len2];
	currentdir[0] = '/';
	return sceMcResSucceed;
}

/*
 * Prepares the erase block of cluster for writing, once for each block in a
 * row: with flag, erases it and tests that its pages take data and erase
 * again. Returns 1 when the block is ready, 0 when it is bad (and is left to
 * the replacement of bad blocks), a negative number for the step that failed.
 */
int mcman_writecluster(int port, int slot, int cluster, int flag)
{
	MCDevInfo *mcdi;
	int i, j, r, block, page, pageword_cnt;
	u_int mark_pattern;

	mcdi = &mcman_devinfos[port][slot];

	block = cluster / mcdi->clusters_per_block;

	if (mcman_wr_port == port && mcman_wr_slot == slot && mcman_wr_block == block)
		return mcman_wr_result;

	mcman_wr_port = port;
	mcman_wr_slot = slot;
	mcman_wr_block = block;
	mcman_wr_result = -9; /* NOTE: bug: early returns can leave this cached instead of 0. */

	for (j = 0; j < MC_MAX_BAD_BLOCKS; j++) {
		if (mcdi->bad_block_list[j] < 0)
			break;
		if (mcdi->bad_block_list[j] == block) {
			mcman_wr_result = 0;
			return 0;
		}
	}

	if (flag) {
		for (i = 1; i < mcdi->blocksize; i++)
			mcman_pagedata[i] = NULL;
		mcman_pagedata[0] = mcman_rawpage;

		pageword_cnt = mcdi->pagesize / sizeof(u_int);
		page = block * mcdi->blocksize;

		if (!(mcdi->cardflags & CF_ERASE_ZEROES))
			mark_pattern = 0;
		else
			mark_pattern = 0xffffffff;

		for (j = 0; j < pageword_cnt; j++)
			((u_int *)mcman_rawpage)[j] = mark_pattern;

		/* prepare the ECC for the test pattern, the inverse of an erased page */
		r = McEraseBlock(port, slot, block, mcman_pagedata, mcman_eccbytes);
		if (r == sceMcResFailReplace)
			return 0;
		if (r != sceMcResSucceed)
			return -1;

		/* test all pages except page zero */
		for (i = 1; i < mcdi->blocksize; i++) {
			r = McWritePage(port, slot, i + page, mcman_rawpage, mcman_eccbytes);
			if (r == sceMcResFailReplace)
				return 0;
			if (r != sceMcResSucceed)
				return -2;
		}

		for (i = 1; i < mcdi->blocksize; i++) {
			r = McReadPage(port, slot, i + page, mcman_rawpage);
			if (r == sceMcResNoFormat)
				return 0;
			if (r != sceMcResSucceed)
				return -3;

			for (j = 0; j < pageword_cnt; j++) {
				if (((u_int *)mcman_rawpage)[j] != mark_pattern) {
					mcman_wr_result = 0;
					return 0;
				}
			}
		}

		/* page 0 the same way */
		r = McEraseBlock(port, slot, block, NULL, NULL);
		if (r == sceMcResFailReplace)
			return 0;
		if (r != sceMcResSucceed)
			return -1;

		r = McWritePage(port, slot, page, mcman_rawpage, mcman_eccbytes);
		if (r == sceMcResFailReplace)
			return 0;
		if (r != sceMcResSucceed)
			return -2;

		r = McReadPage(port, slot, page, mcman_rawpage);
		if (r == sceMcResNoFormat)
			return 0;
		if (r != sceMcResSucceed)
			return -3;

		for (j = 0; j < pageword_cnt; j++) {
			if (((u_int *)mcman_rawpage)[j] != mark_pattern) {
				mcman_wr_result = 0;
				return 0;
			}
		}

		/* erased at last, every page must read back as erased */
		r = McEraseBlock(port, slot, block, NULL, NULL);
		if (r == sceMcResFailReplace)
			return 0;
		if (r != sceMcResSucceed)
			return -4;

		for (i = 0; i < mcdi->blocksize; i++) {
			r = McReadPage(port, slot, i + page, mcman_rawpage);
			if (r != sceMcResSucceed)
				return -5;

			for (j = 0; j < pageword_cnt; j++) {
				if (((u_int *)mcman_rawpage)[j] != ~mark_pattern) {
					mcman_wr_result = 0;
					return 0;
				}
			}
		}
	}

	mcman_wr_result = 1;
	return mcman_wr_result;
}

/*
 * Marks the entry at fsindex in the directory at cluster as existing (flags)
 * or deleted (!flags), with the clusters of its chain in the FAT; an open
 * entry, "." and ".." are refused.
 */
int McSetDirEntryState(int port, int slot, int cluster, int fsindex, int flags)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McFsEntry *fse;
	int fat_entry;
	int r, i, fat_index;

	r = McReadDirEntry(port, slot, cluster, fsindex, &fse);
	if (r != sceMcResSucceed)
		return r;

	if (fse->name[0] == '.' && (fse->name[1] == 0 || fse->name[1] == '.'))
		return sceMcResNoEntry;

	for (i = 0; i < MCMAN_MAXFD; i++) {
		if (mcman_fdtable[i].status && mcman_fdtable[i].port == port && mcman_fdtable[i].slot == slot
		    && mcman_fdtable[i].cluster == cluster && mcman_fdtable[i].fsindex == fsindex)
			return sceMcResDeniedPermit;
	}

	if (flags == 0)
		fse->mode &= ~sceMcFileAttrExists;
	else
		fse->mode |= sceMcFileAttrExists;
	Mc1stCacheEntSetWrFlagOff();

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	fat_index = fse->cluster;
	if (fat_index < 0)
		return sceMcResSucceed;

	if (fat_index < mcdi->free_search_start)
		mcdi->free_search_start = fat_index;
	mcdi->unknown5 = -1;

	do {
		r = McGetFATentry(port, slot, fat_index, &fat_entry);
		if (r != sceMcResSucceed)
			return r;

		if (flags == 0) {
			if (!(fat_entry & MC_FAT_INUSE))
				return sceMcResSucceed;
			fat_entry &= ~MC_FAT_INUSE;
			mcdi->freeclusters++;
			if (fat_index < mcdi->free_search_start)
				mcdi->free_search_start =
				    fat_entry; /* NOTE: bug: saves the next link instead of the freed index. */
		} else {
			if (fat_entry & MC_FAT_INUSE)
				return sceMcResSucceed;
			fat_entry |= MC_FAT_INUSE;
			mcdi->freeclusters--;
		}

		r = McSetFATentry(port, slot, fat_index, fat_entry);
		if (r != sceMcResSucceed)
			return r;

		fat_index = fat_entry & ~MC_FAT_INUSE;
	} while (fat_index != ~MC_FAT_INUSE);

	return sceMcResSucceed;
}

/*
 * Lists the entries matching dirname into info, up to maxent of them (all
 * with a negative maxent, which only counts them); flags 0 starts the list,
 * others go on with it. Returns the entries listed.
 */
int mcman_getdir2(int port, int slot, const u_char *dirname, int flags, int maxent, sceMcTblGetDir *info)
{
	McFsEntry *fse;
	u_char *p;
	int r, nument;

	nument = 0;
	flags &= MC_GETDIR_FLAGS;

	if (flags == 0) {
		int pos;

		/* the directory part of dirname, and the name to match */
		strncpy(mcman_curdirpath, dirname, sizeof(mcman_curdirpath) - 1);
		mcman_curdirpath[sizeof(mcman_curdirpath) - 1] = 0;

		pos = -1;
		for (;;) {
			p = mcman_curdirpath + 1;
			r = mcman_chrpos(&p[pos], '/');
			if (r < 0)
				break;
			pos += 1 + r;
		}

		if (pos > 0)
			mcman_curdirpath[pos] = 0;
		else if (pos == 0)
			*p = 0;
		else
			p[-1] = 0;

		mcman_curdirname = dirname + pos + 1;

		r = mcman_cachedirentry(port, slot, mcman_curdirpath, NULL, &fse, 1);
		if (r > 0)
			return sceMcResNoEntry;
		if (r < 0)
			return r;

		if (!(fse->mode & sceMcFileAttrSubdir)) {
			mcman_curdircluster = -1;
			return sceMcResNoEntry;
		}

		mcman_curdircluster = fse->cluster;
		mcman_curdirlength = fse->length;

		/* skip both "." and ".." in the root */
		if (fse->cluster == mcman_devinfos[port][slot].rootdir_cluster && fse->dir_entry == 0)
			mcman_curdirmaxent = 2;
		else
			mcman_curdirmaxent = 0;
	} else {
		if (mcman_curdircluster < 0)
			return sceMcResNoEntry;
	}

	while (maxent != 0) {
		if (mcman_curdirmaxent >= mcman_curdirlength)
			break;

		r = McReadDirEntry(port, slot, mcman_curdircluster, mcman_curdirmaxent, &fse);
		if (r != sceMcResSucceed)
			return r;

		mcman_curdirmaxent++;

		if (!(fse->mode & sceMcFileAttrExists))
			continue;
		if ((fse->mode & sceMcFileAttrHidden) && !PS1CardFlag)
			continue;
		if (!mcman_checkdirpath(fse->name, mcman_curdirname))
			continue;

		if (maxent < 0) {
			nument++;
			continue;
		}

		mcman_wmemset(&info[nument], sizeof(sceMcTblGetDir), 0);

		if (mcman_curdirmaxent == 2) {
			/* "..": the entry of the parent, through the "." of both */
			r = McReadDirEntry(port, slot, mcman_curdircluster, 0, &fse);
			if (r != sceMcResSucceed)
				return r;
			r = McReadDirEntry(port, slot, fse->cluster, 0, &fse);
			if (r != sceMcResSucceed)
				return r;
			r = McReadDirEntry(port, slot, fse->cluster, fse->dir_entry, &fse);
			if (r != sceMcResSucceed)
				return r;
			strcpy(info[nument].EntryName, "..");
		} else if (mcman_curdirmaxent == 1) {
			/* ".": the entry of the directory itself */
			r = McReadDirEntry(port, slot, mcman_curdircluster, 0, &fse);
			if (r != sceMcResSucceed)
				return r;
			r = McReadDirEntry(port, slot, fse->cluster, fse->dir_entry, &fse);
			if (r != sceMcResSucceed)
				return r;
			strcpy(info[nument].EntryName, ".");
		} else {
			strncpy(info[nument].EntryName, fse->name, sizeof(info->EntryName));
		}

		info[nument].AttrFile = fse->mode;
		info[nument].Reserve1 = fse->reserve1;
		info[nument].Reserve2 = fse->attr;
		memcpy(&info[nument]._Create, &fse->created, sizeof(sceMcStDateTime));
		memcpy(&info[nument]._Modify, &fse->modified, sizeof(sceMcStDateTime));
		if (!(fse->mode & sceMcFileAttrSubdir))
			info[nument].FileSizeByte = fse->length;

		nument++;
		maxent--;
	}

	return nument;
}

/*
 * Deletes filename (flags 0), or brings a deleted entry back (flags 1); a
 * directory must be empty.
 */
int mcman_delete2(int port, int slot, const u_char *filename, int flags)
{
	McCacheDir cacheDir;
	McFsEntry *fse;
	int r, i, length, cluster;

	if (!mcman_checkpath(filename))
		goto missing;

	r = mcman_cachedirentry(port, slot, filename, &cacheDir, &fse,
	    flags == 0); /* NOTE: bug: maxent is uninitialized. */
	if (r == MC_PATH_HIDDEN)
		return sceMcResDeniedPermit;
	if (r > 0)
		goto missing;
	if (r < 0)
		goto failed;

	if (flags == 0) {
		if (!(fse->mode & sceMcFileAttrExists))
			goto missing;
	} else {
		if (fse->mode & sceMcFileAttrExists)
			goto missing;
	}

	if (!PS1CardFlag && flags == 0 && !(fse->mode & sceMcFileAttrWriteable))
		return sceMcResDeniedPermit;

	/* not the root */
	if (fse->cluster == 0 && fse->dir_entry == 0)
		return sceMcResNoEntry;

	if (flags == 0 && (fse->mode & sceMcFileAttrSubdir)) {
		/* only "." and ".." may be left in it */
		length = fse->length;
		cluster = fse->cluster;
		for (i = 2; i < length; i++) {
			r = McReadDirEntry(port, slot, cluster, i, &fse);
			if (r != sceMcResSucceed)
				goto failed;
			if (fse->mode & sceMcFileAttrExists)
				return sceMcResNotEmpty;
		}
	}

	r = McSetDirEntryState(port, slot, cacheDir.cluster, cacheDir.fsindex, flags);
	if (r != sceMcResSucceed)
		goto failed;

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	return sceMcResSucceed;

missing:
	return sceMcResNoEntry;
failed:
	return r;
}

/*
 * Finishes a write cut short: when backup block 2 names a block, the copy of
 * it in backup block 1 is written there. Backup block 2 is erased at the end.
 */
int mcman_checkBackupBlocks(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *mce;
	int r, r2, i, j, block1, block2;

	r = McReadPage(port, slot, mcdi->backup_block2 * mcdi->blocksize, mcman_rawpage);
	block1 = *(int *)mcman_rawpage;
	if ((mcdi->cardflags & CF_ERASE_ZEROES) && block1 == 0)
		block1 = -1;
	if (block1 != -1)
		block1 &= ~MC_BACKUP_MARKER;

	r2 = McReadPage(port, slot, mcdi->backup_block2 * mcdi->blocksize + 1, mcman_rawpage);
	block2 = *(int *)mcman_rawpage;
	if ((mcdi->cardflags & CF_ERASE_ZEROES) && block2 == 0)
		block2 = -1;
	if (block2 != -1)
		block2 &= ~MC_BACKUP_MARKER;

	if ((block1 == -1 || block2 != -1) && r >= 0 && r2 >= 0) { /* NOTE: bug: block2 alone selects block -1. */
		if (block1 == -1 && block2 == block1)
			return sceMcResSucceed;

		/* the copy, cluster by cluster */
		for (i = 0; i < mcdi->clusters_per_block; i++) {
			r = McReadCluster(port, slot, mcdi->backup_block1 * mcdi->clusters_per_block + i, &mce);
			if (r != sceMcResSucceed)
				return r;
			mce->rd_flag = 1;

			for (j = 0; j < mcdi->pages_per_cluster; j++)
				mcman_pagedata[i * mcdi->pages_per_cluster + j] = mce->cl_data + j * mcdi->pagesize;
		}

		r = McEraseBlock(port, slot, block1, mcman_pagedata, mcman_eccbytes);
		if (r != sceMcResSucceed)
			return r;

		for (j = 0; j < mcdi->blocksize; j++) {
			r = McWritePage(port, slot, block1 * mcdi->blocksize + j, mcman_pagedata[j],
			    mcman_eccbytes + MC_SPARE_SIZE(mcdi->pagesize) * j);
			if (r != sceMcResSucceed)
				return r;
		}

		for (i = 0; i < mcdi->clusters_per_block; i++)
			mcman_freecluster(port, slot, mcdi->backup_block1 * mcdi->clusters_per_block + i);
	}

	r = McEraseBlock(port, slot, mcdi->backup_block2, NULL, NULL);
	return r;
}

/*
 * Erase good blocks and write the inverse of the erased pattern to bad
 * blocks. Use the saved list on a formatted card. Otherwise reject blocks
 * with a page reporting sceMcResNoFormat or, without ECC, too few bytes
 * differing from the bad block pattern. Erase block zero last.
 */
int mcman_unformat2(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int r, i, j, z, l, page, pageword_cnt, blocks_on_card, err_cnt, err_limit;
	u_int mark_pattern;

	blocks_on_card = mcdi->clusters_per_card / mcdi->clusters_per_block;
	pageword_cnt = mcdi->pagesize / sizeof(u_int);

	mark_pattern = 0xffffffff;
	if (!(mcdi->cardflags & CF_ERASE_ZEROES))
		mark_pattern = 0;

	for (l = 0; l < pageword_cnt; l++)
		((u_int *)mcman_rawpage)[l] = mark_pattern;
	for (l = 0; l < sizeof(mcman_eccbytes) / sizeof(u_int); l++)
		((u_int *)mcman_eccbytes)[l] = mark_pattern;

	/* minimum number of bytes differing from the bad block pattern */
	err_limit = mcdi->clusters_per_block * 64;
	for (i = 1; i < blocks_on_card; i++) {
		page = i * mcdi->blocksize;

		if (mcdi->cardform > MC_FORMAT_UNKNOWN) {
			for (j = 0; j < MC_MAX_BAD_BLOCKS; j++) {
				if (mcdi->bad_block_list[j] <= 0) {
					j = MC_MAX_BAD_BLOCKS;
					break;
				}
				if (mcdi->bad_block_list[j] == i)
					break;
			}
		} else {
			err_cnt = 0;
			j = -1;
			for (z = 0; z < mcdi->blocksize; z++) {
				r = McReadPage(port, slot, page + z, mcman_rawpage);
				if (r == sceMcResNoFormat) {
					j = -2;
					break;
				}
				if (r != sceMcResSucceed)
					return -42;

				if (!(mcdi->cardflags & CF_USE_ECC)) {
					for (l = 0; l < mcdi->pagesize; l++) {
						if (mcman_rawpage[l] != (mark_pattern & 0xff))
							err_cnt++;
						if (err_cnt >= err_limit) {
							j = MC_MAX_BAD_BLOCKS;
							break;
						}
					}
					if (j != -1)
						break;
				}
			}
			if ((mcdi->cardflags & CF_USE_ECC) && j == -1)
				j = MC_MAX_BAD_BLOCKS;
		}

		if (j == MC_MAX_BAD_BLOCKS) {
			r = McEraseBlock(port, slot, i, NULL, NULL);
			if (r != sceMcResSucceed)
				return -43;
		} else {
			for (l = 0; l < pageword_cnt; l++)
				((u_int *)mcman_rawpage)[l] = mark_pattern;

			for (z = 0; z < mcdi->blocksize; z++) {
				r = McWritePage(port, slot, z + page, mcman_rawpage, mcman_eccbytes);
				if (r != sceMcResSucceed && r != sceMcResFailReplace)
					return -44;
			}
		}
	}

	r = McEraseBlock(port, slot, 0, NULL, NULL);
	if (r != sceMcResSucceed)
		return -45;
	return sceMcResSucceed;
}

/* the test patterns McCheckBlock() writes */
#define MC_CHECK_PATTERN1   0x5a5aa5a5
#define MC_CHECK_PATTERN2   0xa5a55a5a

/*
 * Tests block: its pages must read back (with their ECC), then take two test
 * patterns. Returns 0 after requesting a final erase, 1 after attempting
 * to mark a bad block, or a negative error code.
 */
int McCheckBlock(int port, int slot, int block)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int i, j, ecc_count, pageword_cnt, page, flag;
	u_int mark_pattern;

	page = block * mcdi->blocksize;
	pageword_cnt = mcdi->pagesize / sizeof(u_int);
	ecc_count = mcdi->pagesize / MC_CHUNKSIZE;

	/* a block in the list of bad blocks is bad without a test */
	if (mcdi->cardform > MC_FORMAT_UNKNOWN) {
		for (flag = 0; flag < MC_MAX_BAD_BLOCKS; flag++) {
			if (mcdi->bad_block_list[flag] <= 0)
				break;
			if (mcdi->bad_block_list[flag] == block)
				goto done;
		}
	}

	flag = MC_MAX_BAD_BLOCKS;

	for (i = 0; i < mcdi->blocksize; i++) {
		if (mcman_readpage(port, slot, i + page, mcman_rawpage, mcman_eccbytes) != sceMcResSucceed)
			return -45;

		if ((mcman_devinfos[port][slot].cardflags & CF_USE_ECC)
		    && mcman_eccbytes[mcman_sparesize(port, slot) - 1] != 0xff) {
			/* 3 bytes of ECC for each 128 bytes */
			for (j = 0; j < ecc_count; j++) {
				if (mcman_correctdata(&mcman_rawpage[j * MC_CHUNKSIZE],
				        &mcman_eccbytes[j * MC_ECC_BYTES_PER_CHUNK])
				    != sceMcResSucceed) {
					flag = -1;
					goto done;
				}
			}
		}
	}

	for (j = 0; j < pageword_cnt; j++)
		((u_int *)mcman_rawpage)[j] = MC_CHECK_PATTERN1;
	for (j = 0; j < sizeof(mcman_eccbytes) / sizeof(u_int); j++)
		((u_int *)mcman_eccbytes)[j] = MC_CHECK_PATTERN1;

	if (McEraseBlock(port, slot, block, NULL, NULL) != sceMcResSucceed) {
		if (mcman_probePS2Card2(port, slot) != sceMcResSucceed)
			return -41;
		flag = -1;
		goto done;
	}

	for (i = 0; i < mcdi->blocksize; i++) {
		if (McWritePage(port, slot, i + page, mcman_rawpage, mcman_eccbytes) != sceMcResSucceed) {
			if (mcman_probePS2Card2(port, slot) != sceMcResSucceed)
				return -44;
			flag = -1;
			goto done;
		}
	}

	for (i = 0; i < mcdi->blocksize; i++) {
		if (mcman_readpage(port, slot, i + page, mcman_rawpage, mcman_eccbytes) != sceMcResSucceed)
			return -45;

		for (j = 0; j < pageword_cnt; j++) {
			if (((u_int *)mcman_rawpage)[j] != MC_CHECK_PATTERN1) {
				flag = -1;
				goto done;
			}
		}
		for (j = 0; j < sizeof(mcman_eccbytes) / sizeof(u_int); j++) {
			if (((u_int *)mcman_eccbytes)[j] != MC_CHECK_PATTERN1) {
				flag = -1;
				goto done;
			}
		}
	}

	for (j = 0; j < pageword_cnt; j++)
		((u_int *)mcman_rawpage)[j] = MC_CHECK_PATTERN2;
	for (j = 0; j < sizeof(mcman_eccbytes) / sizeof(u_int); j++)
		((u_int *)mcman_eccbytes)[j] = MC_CHECK_PATTERN2;

	if (McEraseBlock(port, slot, block, NULL, NULL) != sceMcResSucceed) {
		if (mcman_probePS2Card2(port, slot) != sceMcResSucceed)
			return -42;
		flag = -1;
		goto done;
	}

	for (i = 0; i < mcdi->blocksize; i++) {
		if (McWritePage(port, slot, i + page, mcman_rawpage, mcman_eccbytes) != sceMcResSucceed) {
			if (mcman_probePS2Card2(port, slot) != sceMcResSucceed)
				return -46;
			flag = -1;
			goto done;
		}
	}

	for (i = 0; i < mcdi->blocksize; i++) {
		if (mcman_readpage(port, slot, i + page, mcman_rawpage, mcman_eccbytes) != sceMcResSucceed)
			return -47;

		for (j = 0; j < pageword_cnt; j++) {
			if (((u_int *)mcman_rawpage)[j] != MC_CHECK_PATTERN2) {
				flag = -1;
				goto done;
			}
		}
		for (j = 0; j < sizeof(mcman_eccbytes) / sizeof(u_int); j++) {
			if (((u_int *)mcman_eccbytes)[j] != MC_CHECK_PATTERN2) {
				flag = -1;
				goto done;
			}
		}
	}

done:
	if (flag == MC_MAX_BAD_BLOCKS) {
		McEraseBlock(port, slot, block, NULL, NULL); /* NOTE: bug: ignores erase errors. */
		return 0;
	}

	if (!(mcdi->cardflags & CF_ERASE_ZEROES))
		mark_pattern = 0;
	else
		mark_pattern = 0xffffffff;

	for (j = 0; j < pageword_cnt; j++)
		((u_int *)mcman_rawpage)[j] = mark_pattern;
	for (j = 0; j < sizeof(mcman_eccbytes) / sizeof(u_int); j++)
		((u_int *)mcman_eccbytes)[j] = mark_pattern;

	for (i = 0; i < mcdi->blocksize; i++) {
		if (McWritePage(port, slot, i + page, mcman_rawpage, mcman_eccbytes) != sceMcResSucceed) {
			if (mcman_probePS2Card2(port, slot) != sceMcResSucceed)
				return -48;
		}
	}

	return 1;
}

/*
 * Deletes the entry at fsindex in the directory at cluster and, for a
 * directory, every entry in it and below it; with a length, only the entries
 * of the directory whose first cluster is cluster. The entries in the first
 * cluster of a directory, "." and "..", stay.
 */
int mcman_deletedir(int port, int slot, int cluster, int fsindex, int length)
{
	McFsEntry *fse;
	int fat_entry;
	int r, i, count;

	if (length == 0) {
		r = McReadDirEntry(port, slot, cluster, fsindex, &fse);
		if (r != sceMcResSucceed)
			return r;
		if (!(fse->mode & sceMcFileAttrSubdir))
			return McSetDirEntryState(port, slot, cluster, fsindex, 0);
		fat_entry = fse->cluster;
		count = fse->length;
	} else {
		fat_entry = cluster;
		count = length;
	}

	r = McGetFATentry(port, slot, fat_entry, &fat_entry);
	if (r != sceMcResSucceed)
		return r;

	i = 2;
	while (fat_entry < 0) { /* NOTE: bug: uses unmasked links including MC_FAT_END. */
		if (i >= count)
			break;
		r = McReadDirEntry(port, slot, fat_entry, 0, &fse);
		if (r != sceMcResSucceed)
			return r;
		if (fse->mode & sceMcFileAttrExists)
			mcman_deletedir(port, slot, fat_entry, 0, 0); /* NOTE: bug: ignores recursive errors. */

		if (++i >= count) /* NOTE: bug: counts only one entry per pair. */
			break;
		r = McReadDirEntry(port, slot, fat_entry, 1, &fse);
		if (r != sceMcResSucceed)
			return r;
		if (fse->mode & sceMcFileAttrExists)
			mcman_deletedir(port, slot, fat_entry, 1, 0); /* NOTE: bug: ignores recursive errors. */

		r = McGetFATentry(port, slot, fat_entry, &fat_entry);
		if (r != sceMcResSucceed)
			return r;
	}

	if (length != 0)
		return sceMcResSucceed;
	return McSetDirEntryState(port, slot, cluster, fsindex, 0);
}

/*
 * Renames oldname to newname, in the same directory: to a new name through
 * mcman_setinfo2(); over an entry that exists, of the same kind (an empty
 * directory for a directory), whose clusters are freed.
 */
int mcman_rename2(int port, int slot, const u_char *oldname, const u_char *newname)
{
	MCDevInfo *mcdi;
	McCacheDir cacheDir1, cacheDir2;
	sceMcTblGetDir info;
	int fat_entry;
	int r, r1, r2, i, fat_index;

	if (oldname[0] == 0 || newname[0] == 0)
		return sceMcResNoEntry;

	cacheDir1.maxent = -1;
	cacheDir2.maxent = -1;
	mcdi = &mcman_devinfos[port][slot];

	mcman_rnfse = NULL;
	r1 = mcman_cachedirentry(port, slot, oldname, &cacheDir1, &mcman_rnfse, 1);
	if (r1 < 0)
		return r1;
	if (mcman_rnfse != NULL)
		mcman_rnsrc = *mcman_rnfse;

	mcman_rnfse = NULL;
	r2 = mcman_cachedirentry(port, slot, newname, &cacheDir2, &mcman_rnfse, 1);
	if (r2 < 0)
		return r2;
	if (mcman_rnfse != NULL)
		mcman_rndst = *mcman_rnfse;

	if (r1 == MC_PATH_NEW || r1 == MC_PATH_MISSING || r2 == MC_PATH_MISSING)
		return sceMcResNoEntry;
	if (r1 == MC_PATH_HIDDEN || r2 == MC_PATH_HIDDEN)
		return sceMcResDeniedPermit;

	/* both in the same directory */
	if (r2 == MC_PATH_FOUND) {
		if (cacheDir1.cluster != cacheDir2.cluster)
			return sceMcResNoEntry;
	} else {
		r = McReadDirEntry(port, slot, cacheDir2.cluster, cacheDir2.fsindex, &mcman_rnfse);
		if (r != sceMcResSucceed)
			return r;
		if (cacheDir1.cluster != mcman_rnfse->cluster)
			return sceMcResNoEntry;
	}

	if (r2 == MC_PATH_NEW) {
		/* a new name: the last element of newname */
		i = -1;
		while ((r = mcman_chrpos(newname + i + 1, '/')) >= 0)
			i += 1 + r;
		strcpy(info.EntryName, newname + i + 1); /* NOTE: bug: the last component can overflow EntryName. */

		r = mcman_setinfo2(port, slot, oldname, &info, MC_INFO_NAME);
		if (r != sceMcResSucceed)
			return r;
		return McFlushCache(port, slot);
	}

	/* over an entry that exists */
	if (cacheDir1.fsindex == cacheDir2.fsindex)
		return sceMcResNoEntry;

	if ((mcman_rnsrc.mode & sceMcFileAttrSubdir) != (mcman_rndst.mode & sceMcFileAttrSubdir))
		return sceMcResNotEmpty;

	if (mcman_rnsrc.mode & sceMcFileAttrSubdir) {
		for (i = 2; i < mcman_rndst.length; i++) {
			r = McReadDirEntry(port, slot, mcman_rndst.cluster, i, &mcman_rnfse);
			if (r != sceMcResSucceed)
				return r;
			if (mcman_rnfse->mode & sceMcFileAttrExists)
				return sceMcResNotEmpty;
		}
	}

	for (i = 0; i < MCMAN_MAXFD; i++) {
		if (mcman_fdtable[i].status && mcman_fdtable[i].port == port && mcman_fdtable[i].slot == slot
		    && mcman_fdtable[i].cluster == cacheDir2.cluster && mcman_fdtable[i].fsindex == cacheDir2.fsindex)
			return sceMcResDeniedPermit;
	}

	if (!PS1CardFlag && !(mcman_rndst.mode & sceMcFileAttrWriteable))
		return sceMcResDeniedPermit;

	/* the old entry goes ... */
	McReadDirEntry(port, slot, cacheDir1.cluster, cacheDir1.fsindex,
	    &mcman_rnfse); /* NOTE: bug: tests stale r1 below. */
	if (r1 < 0)
		return r1;
	if (r1 > 0)
		return sceMcResNoEntry;
	mcman_rnfse->mode &= ~sceMcFileAttrExists;
	Mc1stCacheEntSetWrFlagOff();

	/* ... to the place of the other, with its name */
	r2 = McReadDirEntry(port, slot, cacheDir2.cluster, cacheDir2.fsindex, &mcman_rnfse);
	if (r2 < 0)
		return r2;
	if (r2 > 0)
		return sceMcResNoEntry;
	*mcman_rnfse = mcman_rnsrc;
	memcpy(mcman_rnfse->name, mcman_rndst.name, sizeof(mcman_rnfse->name));
	Mc1stCacheEntSetWrFlagOff();

	if (mcman_rnsrc.mode & sceMcFileAttrSubdir) {
		/* its "." gives its new place */
		r1 = McReadDirEntry(port, slot, mcman_rnsrc.cluster, 0, &mcman_rnfse);
		if (r1 < 0)
			return r1;
		mcman_rnfse->dir_entry = cacheDir2.fsindex;
		Mc1stCacheEntSetWrFlagOff();
	}

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;

	/* the clusters of the other are free */
	fat_index = mcman_rndst.cluster;
	if (fat_index < 0)
		return sceMcResSucceed;

	if (fat_index < mcdi->free_search_start)
		mcdi->free_search_start = fat_index;
	mcdi->unknown5 = -1;

	do {
		r = McGetFATentry(port, slot, fat_index, &fat_entry);
		if (r != sceMcResSucceed)
			return r;
		if (!(fat_entry & MC_FAT_INUSE))
			break;
		fat_entry &= ~MC_FAT_INUSE;
		if (fat_index < mcdi->free_search_start)
			mcdi->free_search_start =
			    fat_entry; /* NOTE: bug: saves the next link instead of the freed index. */

		r = McSetFATentry(port, slot, fat_index, fat_entry);
		if (r != sceMcResSucceed)
			return r;
		fat_index = fat_entry & ~MC_FAT_INUSE;
		mcdi->freeclusters++;
	} while (fat_index != ~MC_FAT_INUSE);

	r = McFlushCache(port, slot);
	if (r != sceMcResSucceed)
		return r;
	return sceMcResSucceed;
}
