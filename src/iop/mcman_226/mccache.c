/*
 * The cache of clusters: the clusters read from the cards, kept until they
 * are written back, in the order they were last used; and the clusters of
 * the root directories.
 */

#include <sysclib.h>
#include "mcman_internal.h"

#define MC_ERR_PS1_WRITE               (-50)
#define MC_ERR_BLOCK_READ              (-51)
#define MC_ERR_BACKUP_ERASE            (-52)
#define MC_ERR_LOG_BEGIN               (-53)
#define MC_ERR_BACKUP_WRITE            (-54)
#define MC_ERR_LOG_END                 (-55)
#define MC_ERR_BLOCK_ERASE             (-56)
#define MC_ERR_DIR_CHAIN               (-70)
#define MC_ERR_DIR_READ                (-71)
#define MC_ERR_PS1_DIR_INDEX           (-73)
#define MC_ERR_PS1_DIR_READ            (-74)
#define MC_ERR_SET_IFC_READ            (-75)
#define MC_ERR_SET_FAT_READ            (-76)
#define MC_ERR_GET_IFC_READ            (-78)
#define MC_ERR_GET_FAT_READ            (-79)

#define MC_CACHE_WRITE_ERROR (-57)
#define MC_CACHE_BACKUP_ERROR (-58)
#define MC_CACHE_READ_ERROR (-59)
#define MAX_CACHEENTRY      36

static u_char mcman_cachebuf[MAX_CACHEENTRY * MCMAN_CLUSTERSIZE];
static McCacheEntry mcman_entrycache[MAX_CACHEENTRY];
/* the entries, the one used last first */
static McCacheEntry *mcman_mccache[MAX_CACHEENTRY];
/* the pages of a block, for those of its clusters that are not in the cache */
static u_char mcman_backupbuf[MC_MAX_CLUSTERS_PER_BLOCK * MCMAN_CLUSTERSIZE];
static McFatCache mcman_fatcache[MCMAN_MAXPORT][MCMAN_MAXSLOT];
static McCacheEntry *pmcman_entrycache;
static McCacheEntry **pmcman_mccache;

static int mcman_cachesize = MAX_CACHEENTRY;

void mcman_initcache(void)
{
	int i;

	for (i = 0; i < MAX_CACHEENTRY; i++) {
		mcman_entrycache[i].cl_data = &mcman_cachebuf[i * MCMAN_CLUSTERSIZE];
		mcman_entrycache[i].cluster = -1;
		mcman_mccache[i] = &mcman_entrycache[MAX_CACHEENTRY - 1 - i];
	}

	pmcman_entrycache = mcman_entrycache;
	pmcman_mccache = mcman_mccache;

	for (i = 0; i < MCMAN_MAXSLOT; i++) {
		mcman_devinfos[0][i].unknown3 = -1;
		mcman_devinfos[0][i].unknown4 = -1;
		mcman_devinfos[0][i].unknown5 = -1;
		mcman_devinfos[0][i].freeclusters = -1;
		mcman_devinfos[1][i].unknown3 = -1;
		mcman_devinfos[1][i].unknown4 = -1;
		mcman_devinfos[1][i].unknown5 = -1;
		mcman_devinfos[1][i].freeclusters = -1;
	}

	memset(mcman_fatcache, -1, sizeof(mcman_fatcache));
	for (i = 0; i < MCMAN_MAXSLOT; i++) {
		mcman_fatcache[0][i].entry[0] = 0;
		mcman_fatcache[1][i].entry[0] = 0;
	}
}

int McRetOnly(int fd)
{
	return sceMcResSucceed;
}

/* forgets the clusters of a card, and moves the free entries to the end */
int mcman_clearcache(int port, int slot)
{
	McCacheEntry *mce;
	int i, j;

	for (i = mcman_cachesize - 1; i >= 0; i--) {
		mce = pmcman_mccache[i];
		if (mce->mc_port == port && mce->mc_slot == slot && mce->cluster >= 0) {
			mce->mc_port = -1;
			mce->mc_slot = -1;
			mce->wr_flag = 0;
			mce->cluster = -1;
		}
	}

	for (i = 0; i < mcman_cachesize - 1; i++) {
		mce = pmcman_mccache[i];
		if (mce->cluster < 0) {
			for (j = i + 1; j < mcman_cachesize; j++) {
				if (pmcman_mccache[j]->cluster >= 0)
					break;
			}
			if (j == mcman_cachesize)
				break;
			pmcman_mccache[i] = pmcman_mccache[j];
			pmcman_mccache[j] = mce;
		}
	}

	memset(&mcman_fatcache[port][slot], -1, sizeof(McFatCache));
	mcman_fatcache[port][slot].entry[0] = 0;

	return sceMcResSucceed;
}

McCacheEntry *mcman_getcacheentry(int port, int slot, int cluster)
{
	int i;

	for (i = 0; i < mcman_cachesize; i++) {
		if (pmcman_entrycache[i].mc_port == port && pmcman_entrycache[i].mc_slot == slot
		    && pmcman_entrycache[i].cluster == cluster)
			return &pmcman_entrycache[i];
	}

	return NULL;
}

/* drops a cluster from the cache, without writing it */
void mcman_freecluster(int port, int slot, int cluster)
{
	int i;

	for (i = 0; i < mcman_cachesize; i++) {
		if (pmcman_entrycache[i].mc_port == port && pmcman_entrycache[i].mc_slot == slot
		    && pmcman_entrycache[i].cluster == cluster) {
			pmcman_entrycache[i].cluster = -1;
			pmcman_entrycache[i].wr_flag = 0;
		}
	}
}

int mcman_getFATindex(int port, int slot, int num)
{
	if (num >= MC_FATCACHE_SIZE)
		return -1;

	return mcman_fatcache[port][slot].entry[num];
}

void Mc1stCacheEntSetWrFlagOff(void)
{
	McCacheEntry *mce = *pmcman_mccache;

	mce->wr_flag = -1;
}

McCacheEntry *mcman_get1stcacheEntp(void)
{
	return *pmcman_mccache;
}

/* makes mce the entry used last */
void mcman_addcacheentry(McCacheEntry *mce)
{
	int i;

	for (i = mcman_cachesize - 1; i >= 0; i--) {
		if (pmcman_mccache[i] == mce)
			break;
	}

	for (; i != 0; i--)
		pmcman_mccache[i] = pmcman_mccache[i - 1];

	pmcman_mccache[0] = mce;
}

int McFlushCache(int port, int slot)
{
	McCacheEntry *mce;
	int i, r;

	for (i = mcman_cachesize - 1; i >= 0; i--) {
		mce = pmcman_mccache[i];
		if (mce->mc_port == port && mce->mc_slot == slot && mce->wr_flag != 0) {
			r = mcman_flushcacheentry(mce);
			if (r != sceMcResSucceed)
				return r;
		}
	}

	return sceMcResSucceed;
}

/*
 * Writes dirty PS1 frames or a whole PS2 erase block. For a PS2 block
 * with cached data read from the card, backup block 1 holds the copy
 * and backup block 2 records the block number before and after the copy.
 */
int mcman_flushcacheentry(McCacheEntry *mce)
{
	MCDevInfo *mcdi;
	McCacheEntry *pmce[MC_MAX_CLUSTERS_PER_BLOCK];
	u_char eccbuf[MC_MAX_SPARE_SIZE];
	int block, clusters_per_block, blocksize, pagesize, sparesize, needs_backup, r, i, j, cardtype,
	    pages_per_cluster;

	r = 0;
	if (mce->wr_flag == 0)
		return sceMcResSucceed;

	mcdi = &mcman_devinfos[mce->mc_port][mce->mc_slot];
	pagesize = mcdi->pagesize;
	cardtype = mcdi->cardtype;

	if (cardtype == sceMcTypeNoCard) {
		mce->wr_flag = 0;
		return sceMcResSucceed;
	}

	if (cardtype == sceMcTypePS1 || cardtype == sceMcTypePDA) {
		j = mce->cluster;
		for (i = 0; i < MCMAN_CLUSTERSIZE / pagesize; i++) {
retry_frame:
			if ((mce->wr_flag >> i) & 1) {
				r = McWritePS1PDACard(mce->mc_port, mce->mc_slot, j, mce->cl_data + i * pagesize);
				if (r == sceMcResFailReplace)
					break;
				if (r != sceMcResSucceed)
					return MC_ERR_PS1_WRITE;
			}
			j++;
		}

		if (i == MCMAN_CLUSTERSIZE / pagesize) {
			r = mcman_probePS1Card2(mce->mc_port, mce->mc_slot);
			if (r == PS1_PROBE_BAD_STATUS)
				r = sceMcResFailReplace;
		}

		if (cardtype != sceMcTypePS1) {
			if (r == sceMcResFailReplace)
				return r;
			goto clear_dirty;
		}

		if (r != sceMcResFailReplace)
			goto clear_dirty;

		if ((mce->wr_flag & ~(~0u << i)) == 0)    /* NOTE: bug: first dirty frame failure returns success */
			goto clear_dirty;
		/* Move the preceding dirty frame to a spare and resume writing from there. */
		while (i != 0) {
			i--;
			j--;
			if ((mce->wr_flag >> i) & 1) {
				r = mcman_fillPS1backuparea(mce->mc_port, mce->mc_slot, j);
				if (r != sceMcResSucceed)
					return sceMcResFailReplace;
				goto retry_frame;
			}
		}

clear_dirty:
		mce->wr_flag = 0;
		return sceMcResSucceed;
	}

	clusters_per_block = mcdi->clusters_per_block;
	block = mce->cluster / mcdi->clusters_per_block;
	pages_per_cluster = mcdi->pages_per_cluster;
	blocksize = mcdi->blocksize;
	sparesize = mcman_sparesize(mce->mc_port, mce->mc_slot);

	/* Back up the block if any cached cluster was read from the card. */
	needs_backup = 0;
	memset(pmce, 0, sizeof(pmce));
	for (i = 0; i < mcman_cachesize; i++) {
		if (pmcman_entrycache[i].mc_slot == mce->mc_slot && pmcman_entrycache[i].mc_port == mce->mc_port
		    && pmcman_entrycache[i].cluster / clusters_per_block == block) {
			pmce[pmcman_entrycache[i].cluster % clusters_per_block] = &pmcman_entrycache[i];
			if (pmcman_entrycache[i].rd_flag == 0)
				needs_backup = 1;
		}
	}

	/* the pages of the block: from the cache, or read */
	for (i = 0; i < clusters_per_block; i++) {
		if (pmce[i] != NULL) {
			for (j = 0; j < pages_per_cluster; j++)
				mcman_pagedata[i * pages_per_cluster + j] = pmce[i]->cl_data + j * pagesize;
		} else {
			for (j = 0; j < pages_per_cluster; j++) {
				mcman_pagedata[i * pages_per_cluster + j] =
				    mcman_backupbuf + (i * pages_per_cluster + j) * pagesize;
				if (McReadPage(mce->mc_port, mce->mc_slot,
				        (block * clusters_per_block + i) * pages_per_cluster + j,
				        mcman_pagedata[i * pages_per_cluster + j])
				    != sceMcResSucceed)
					return MC_ERR_BLOCK_READ;
			}
		}
	}

backup:
	if (needs_backup && mcman_replacement.block <= 0) {
		r = McEraseBlock(mce->mc_port, mce->mc_slot, mcdi->backup_block1, mcman_pagedata, mcman_eccbytes);
		if (r == sceMcResFailReplace) {
			mcdi->backup_block1 = mcman_replaceBackupBlock(mce->mc_port, mce->mc_slot,
			    mcdi->backup_block1);    /* NOTE: bug: errors become block numbers */
			goto backup;
		}
		if (r != sceMcResSucceed)
			return MC_ERR_BACKUP_ERASE;

		*(u_int *)mcman_rawpage = block | MC_BACKUP_MARKER;
		for (i = 0; i < pagesize / MC_CHUNKSIZE; i++)
			McDataChecksum(mcman_rawpage + i * MC_CHUNKSIZE, eccbuf + i * MC_ECC_BYTES_PER_CHUNK);

		r = McWritePage(mce->mc_port, mce->mc_slot, mcdi->backup_block2 * blocksize, mcman_rawpage, eccbuf);
		if (r == sceMcResFailReplace) {
			mcdi->backup_block2 = mcman_replaceBackupBlock(mce->mc_port, mce->mc_slot, mcdi->backup_block2);
			goto backup;
		}
		if (r != sceMcResSucceed)
			return MC_ERR_LOG_BEGIN;

		for (j = 0; j < mcdi->blocksize; j++) {
			r = McWritePage(mce->mc_port, mce->mc_slot, mcdi->backup_block1 * blocksize + j,
			    mcman_pagedata[j], mcman_eccbytes + j * sparesize);
			if (r == sceMcResFailReplace) {
				mcdi->backup_block1 =
				    mcman_replaceBackupBlock(mce->mc_port, mce->mc_slot, mcdi->backup_block1);
				goto backup;
			}
			if (r != sceMcResSucceed)
				return MC_ERR_BACKUP_WRITE;
		}

		r = McWritePage(mce->mc_port, mce->mc_slot, mcdi->backup_block2 * blocksize + 1, mcman_rawpage, eccbuf);
		if (r == sceMcResFailReplace) {
			mcdi->backup_block2 = mcman_replaceBackupBlock(mce->mc_port, mce->mc_slot, mcdi->backup_block2);
			goto backup;
		}
		if (r != sceMcResSucceed)
			return MC_ERR_LOG_END;
	}

	r = McEraseBlock(mce->mc_port, mce->mc_slot, block, mcman_pagedata, mcman_eccbytes);
	if (r == sceMcResFailReplace) {
		r = mcman_fillbackupblock1(mce->mc_port, mce->mc_slot, block, mcman_pagedata, mcman_eccbytes);
		for (i = 0; i < clusters_per_block; i++) {
			if (pmce[i] != NULL)
				pmce[i]->wr_flag = 0;
		}
		if (r == sceMcResFailReplace)
			return r;
		return MC_CACHE_BACKUP_ERROR;
	}
	if (r != sceMcResSucceed)
		return MC_ERR_BLOCK_ERASE;

	/* the pages read from the card first, then those from the cache */
	for (j = 0; j < mcdi->blocksize; j++) {
		if (pmce[j / pages_per_cluster] == NULL) {
			r = McWritePage(mce->mc_port, mce->mc_slot, block * blocksize + j, mcman_pagedata[j],
			    mcman_eccbytes + j * sparesize);
			if (r == sceMcResFailReplace) {
				r = mcman_fillbackupblock1(mce->mc_port, mce->mc_slot, block, mcman_pagedata,
				    mcman_eccbytes);
				for (i = 0; i < clusters_per_block; i++) {
					if (pmce[i] != NULL)
						pmce[i]->wr_flag = 0;
				}
				if (r == sceMcResFailReplace)
					return r;
				return MC_CACHE_BACKUP_ERROR;
			}
			if (r != sceMcResSucceed)
				return MC_CACHE_WRITE_ERROR;
		}
	}

	for (j = 0; j < mcdi->blocksize; j++) {
		if (pmce[j / pages_per_cluster] != NULL) {
			r = McWritePage(mce->mc_port, mce->mc_slot, block * blocksize + j, mcman_pagedata[j],
			    mcman_eccbytes + j * sparesize);
			if (r == sceMcResFailReplace) {
				r = mcman_fillbackupblock1(mce->mc_port, mce->mc_slot, block, mcman_pagedata,
				    mcman_eccbytes);
				for (i = 0; i < clusters_per_block; i++) {
					if (pmce[i] != NULL)
						pmce[i]->wr_flag = 0;
				}
				if (r == sceMcResFailReplace)
					return r;
				return MC_CACHE_BACKUP_ERROR;
			}
			if (r != sceMcResSucceed)
				return MC_CACHE_WRITE_ERROR;
		}
	}

	for (i = 0; i < clusters_per_block; i++) {
		if (pmce[i] != NULL)
			pmce[i]->wr_flag = 0;
	}

	if (needs_backup && mcman_replacement.block <= 0) {
		r = McEraseBlock(mce->mc_port, mce->mc_slot, mcdi->backup_block2, NULL, NULL);
		if (r == sceMcResFailReplace) {
			mcdi->backup_block2 = mcman_replaceBackupBlock(mce->mc_port, mce->mc_slot, mcdi->backup_block2);
			goto backup;
		}
		if (r != sceMcResSucceed)
			return MC_CACHE_WRITE_ERROR;
	}

	return sceMcResSucceed;
}

int McReadCluster(int port, int slot, int cluster, McCacheEntry **pmce)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *mce;
	int i, j, r, block, offset, pages_per_cluster;

	/* the clusters of the bad block being replaced are read from the backup block */
	if (mcman_replacement.block > 0) {
		block = cluster / mcdi->clusters_per_block;
		offset = cluster % mcdi->clusters_per_block;
		if (block == mcman_replacement.block && mcman_replacement.port == port
		    && mcman_replacement.slot == slot) {
			cluster = mcdi->backup_block1 * mcdi->clusters_per_block + offset;
		} else if (mcman_replacement.block > 0) { /* redundant as written */
			for (j = 0; j < mcdi->clusters_per_block; j++) {
				if (mcman_replacement.cluster[j] != 0 && mcman_replacement.cluster[j] == cluster)
					cluster = mcdi->backup_block1 * mcdi->clusters_per_block
					    + j % mcdi->clusters_per_block;
			}
		}
	}

	mce = mcman_getcacheentry(port, slot, cluster);
	if (mce == NULL) {
		mce = pmcman_mccache[mcman_cachesize - 1];
		if (mce->wr_flag != 0) {
			r = mcman_flushcacheentry(mce);
			if (r != sceMcResSucceed)
				return r;
		}

		mce->mc_port = port;
		mce->mc_slot = slot;
		mce->cluster = cluster;
		mce->rd_flag = 0;

		pages_per_cluster = mcdi->pages_per_cluster;
		for (i = 0; i < pages_per_cluster; i++) {
			if (McReadPage(port, slot, cluster * pages_per_cluster + i, mce->cl_data + i * mcdi->pagesize)
			    != sceMcResSucceed)
				return MC_CACHE_READ_ERROR;
		}
	}

	mcman_addcacheentry(mce);
	*pmce = mce;
	return sceMcResSucceed;
}

/*
 * The entry fsindex of the directory starting at cluster. The clusters of
 * the root directory are kept as they are found in its FAT chain.
 */
int McReadDirEntry(int port, int slot, int cluster, int fsindex, McFsEntry **pfse)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *mce;
	int r, i, maxent, index, clust;

	maxent = MC_FATCACHE_MAXENT / (mcdi->cluster_size / sizeof(McFsEntry));
	index = fsindex / (mcdi->cluster_size / sizeof(McFsEntry));
	clust = cluster;
	i = 0;

	if (cluster == 0 && index != 0) {
		if (index < maxent && mcman_fatcache[port][slot].entry[index] >= 0) {
			i = index;
			clust = mcman_fatcache[port][slot].entry[index];
		} else {
			for (i = 0; i < index; i++) {
				if (i >= maxent || mcman_fatcache[port][slot].entry[i] < 0)
					break;
				clust = mcman_fatcache[port][slot].entry[i];
			}
			i--;
		}
	}

	while (i < index) {
		r = McGetFATentry(port, slot, clust, &clust);
		if (r != sceMcResSucceed)
			return MC_ERR_DIR_CHAIN;
		if (clust == MC_FAT_END)
			return sceMcResNoEntry;
		clust &= ~MC_FAT_INUSE;
		i++;
		if (cluster == 0 && i < maxent)
			mcman_fatcache[port][slot].entry[i] = clust;
	}

	r = McReadCluster(port, slot, clust + mcman_devinfos[port][slot].alloc_offset, &mce);
	if (r != sceMcResSucceed)
		return MC_ERR_DIR_READ;

	*pfse = (McFsEntry *)(mce->cl_data
	    + fsindex % (mcman_devinfos[port][slot].cluster_size / sizeof(McFsEntry)) * sizeof(McFsEntry));
	return sceMcResSucceed;
}

/* the entry of a block of a PS1 card, in the frames of block 0 */
int mcman_readdirentryPS1(int port, int slot, int cluster, McFsEntryPS1 **pfse)
{
	McCacheEntry *mce;
	int r, offset, index, pages_per_cluster;

	if (cluster < 0 || cluster >= PS1_NBLOCKS)
		return MC_ERR_PS1_DIR_INDEX;

	pages_per_cluster = MCMAN_CLUSTERSIZE / mcman_devinfos[port][slot].pagesize;
	/* block 1 is in frame 1 */
	index = (cluster + 1) / pages_per_cluster;
	offset = (cluster + 1) % pages_per_cluster;

	r = mcman_readclusterPS1(port, slot, index * pages_per_cluster, &mce);
	if (r != sceMcResSucceed)
		return MC_ERR_PS1_DIR_READ;

	*pfse = (McFsEntryPS1 *)(mce->cl_data + offset * sizeof(McFsEntryPS1));
	(*pfse)->has_metadata = 0;    /* NOTE: bug: always suppresses the metadata */
	return sceMcResSucceed;
}

int McSetFATentry(int port, int slot, int fat_index, int fat_entry)
{
	McCacheEntry *mce;
	int r, indirect_index, indirect_offset, fat_offset;

	indirect_index = fat_index / mcman_devinfos[port][slot].FATentries_per_cluster;
	fat_offset = fat_index % mcman_devinfos[port][slot].FATentries_per_cluster;
	r = indirect_index / mcman_devinfos[port][slot].FATentries_per_cluster;
	indirect_offset = indirect_index % mcman_devinfos[port][slot].FATentries_per_cluster;

	r = McReadCluster(port, slot, mcman_devinfos[port][slot].ifc_list[r], &mce);
	if (r != sceMcResSucceed)
		return MC_ERR_SET_IFC_READ;
	r = McReadCluster(port, slot, ((int *)mce->cl_data)[indirect_offset], &mce);
	if (r != sceMcResSucceed)
		return MC_ERR_SET_FAT_READ;

	((int *)mce->cl_data)[fat_offset] = fat_entry;
	mce->wr_flag = 1;
	return sceMcResSucceed;
}

int McGetFATentry(int port, int slot, int fat_index, int *fat_entry)
{
	McCacheEntry *mce;
	int r, indirect_index, indirect_offset, fat_offset;

	indirect_index = fat_index / mcman_devinfos[port][slot].FATentries_per_cluster;
	fat_offset = fat_index % mcman_devinfos[port][slot].FATentries_per_cluster;
	r = indirect_index / mcman_devinfos[port][slot].FATentries_per_cluster;
	indirect_offset = indirect_index % mcman_devinfos[port][slot].FATentries_per_cluster;

	r = McReadCluster(port, slot, mcman_devinfos[port][slot].ifc_list[r], &mce);
	if (r != sceMcResSucceed)
		return MC_ERR_GET_IFC_READ;
	r = McReadCluster(port, slot, ((int *)mce->cl_data)[indirect_offset], &mce);
	if (r != sceMcResSucceed)
		return MC_ERR_GET_FAT_READ;

	*fat_entry = ((int *)mce->cl_data)[fat_offset];
	return sceMcResSucceed;
}

/* the frames of a PS1 card from page cluster, a cluster of the cache's size */
int mcman_readclusterPS1(int port, int slot, int cluster, McCacheEntry **pmce)
{
	McCacheEntry *mce;
	int i, r, pages_per_cluster;

	mce = mcman_getcacheentry(port, slot, cluster);
	if (mce == NULL) {
		mce = pmcman_mccache[mcman_cachesize - 1];
		if (mce->wr_flag != 0) {
			r = mcman_flushcacheentry(mce);
			if (r != sceMcResSucceed)
				return r;
		}

		mce->mc_port = port;
		mce->mc_slot = slot;
		mce->cluster = cluster;

		pages_per_cluster = MCMAN_CLUSTERSIZE / mcman_devinfos[port][slot].pagesize;
		for (i = 0; i < pages_per_cluster; i++) {
			if (McReadPS1PDACard(port, slot, cluster + i,
			        mce->cl_data + i * mcman_devinfos[port][slot].pagesize)
			    != sceMcResSucceed)
				return MC_CACHE_READ_ERROR;
		}
	}

	mcman_addcacheentry(mce);
	*pmce = mce;
	return sceMcResSucceed;
}
