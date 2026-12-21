/*
 * Backup block 1 holds the data of a failed PS2 block until its clusters
 * have been moved. A failed backup block is replaced from the end of the card.
 */

#include <sysclib.h>
#include "mcman_internal.h"

#define MC_REPLACEMENT_CLUSTERS 8
#define MC_FAT_RESERVED_LIMIT (-10)    /* entries from -9 through -2 are skipped */

McBadBlock mcman_replacement;

/* Takes a new backup block from the end of the clusters, in place of a bad one. */
int mcman_replaceBackupBlock(int port, int slot, int block)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int i;

	if (mcman_replacement.block > 0)
		return sceMcResFailReplace;

	for (i = 0; i < MC_MAX_BAD_BLOCKS; i++) {
		if (mcdi->bad_block_list[i] == -1)
			break;
	}

	if (i >= MC_MAX_BAD_BLOCKS || mcdi->alloc_end - mcdi->max_allocatable_clusters < MC_REPLACEMENT_CLUSTERS)
		return sceMcResFullDevice;

	mcdi->alloc_end -= MC_REPLACEMENT_CLUSTERS;
	mcdi->bad_block_list[i] = block;
	mcman_replacement.port = port;
	mcman_replacement.slot = slot;
	mcman_replacement.block = -1;

	return (mcdi->alloc_end + mcdi->alloc_offset) / mcdi->clusters_per_block;
}

/* Saves the pages of a bad block in backup block 1 until McReplaceBadBlock runs. */
int mcman_fillbackupblock1(int port, int slot, int block, void **pagedata, void *eccdata)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int r, i, j, blocksize, sparesize, page;

	blocksize = mcdi->blocksize;
	sparesize = mcman_sparesize(port, slot);

	if (mcman_replacement.block != 0) {
		if (mcman_replacement.block != block || mcman_replacement.port != port
		    || mcman_replacement.slot != slot)
			return sceMcResFailReplace;
	}

	/* the block of the root directory cannot be replaced */
	if (block == mcdi->alloc_offset / mcdi->clusters_per_block)
		return sceMcResFailReplace;

	r = McEraseBlock(port, slot, mcdi->backup_block2, NULL, NULL);
	if (r != sceMcResSucceed)
		return r;

	r = McEraseBlock(port, slot, mcdi->backup_block1, NULL, NULL);
	if (r != sceMcResSucceed)
		return r;

	for (i = 0; i < MC_MAX_BAD_BLOCKS; i++) {
		if (mcdi->bad_block_list[i] == -1)
			break;
	}
	if (i >= MC_MAX_BAD_BLOCKS)
		return sceMcResFailReplace;

	page = mcdi->backup_block1 * blocksize;
	for (j = 0; j < blocksize; j++) {
		r = McWritePage(port, slot, page + j, pagedata[j], (u_char *)eccdata + j * sparesize);
		if (r != sceMcResSucceed)
			return r;
	}

	mcman_replacement.port = port;
	mcman_replacement.slot = slot;
	mcman_replacement.block = block;
	for (i = 0; i < MC_MAX_CLUSTERS_PER_BLOCK; i++)
		mcman_replacement.cluster[i] = 0;

	return sceMcResSucceed;
}

/*
 * Moves the clusters of the bad block, saved in the backup block 1, to free
 * clusters, and points to them every link that pointed into the bad block:
 * the FAT entries, the indirect FAT, and the first clusters of the files and
 * directories. The clusters of the bad block are then marked bad in the FAT.
 */
int McReplaceBadBlock(void)
{
	int port = mcman_replacement.port;
	int slot = mcman_replacement.slot;
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	int r, i, j, length, fat_length, numifc, clusters_per_block, alloc_offset, first_cluster;
	int offset, clust, cluster, curentry, dircluster, temp;
	u_int pending_mask, previous_mask;
	int parent_entry, fat_cluster;
	int fat_entry[MC_MAX_CLUSTERS_PER_BLOCK];
	McCacheEntry *mce;
	McFsEntry *fse;

	if (mcman_replacement.block == 0)
		return sceMcResSucceed;

	if (mcman_replacement.block < 0) {
		mcman_replacement.block = 0;
		return mcman_clearsuperblock(port, slot);
	}

	McFlushCache(port, slot);    /* NOTE: bug: discards the cache even on a flush error */
	mcman_clearcache(port, slot);

	for (j = 0; j < MC_MAX_BAD_BLOCKS; j++) {
		if (mcdi->bad_block_list[j] == -1)
			break;
	}
	if (j >= MC_MAX_BAD_BLOCKS)
		goto fail;

	if (mcdi->alloc_end >= mcdi->max_allocatable_clusters + MC_REPLACEMENT_CLUSTERS) {
		mcdi->max_allocatable_clusters += MC_REPLACEMENT_CLUSTERS;
		mcdi->bad_block_list[j] = mcman_replacement.block;
	}

	fat_length = (mcdi->clusters_per_card * sizeof(u_int) - 1) / mcdi->cluster_size + 1;
	numifc = (fat_length * sizeof(u_int) - 1) / mcdi->cluster_size + 1;
	if (numifc > MC_MAX_IFC_CLUSTERS) {
		numifc = MC_MAX_IFC_CLUSTERS;
		fat_length = mcdi->FATentries_per_cluster * MC_MAX_IFC_CLUSTERS;
	}

	clusters_per_block = mcdi->clusters_per_block;
	first_cluster = mcman_replacement.block * clusters_per_block;
	alloc_offset = mcdi->alloc_offset;

	/* the clusters in use, of those saved */
	pending_mask = ~(~0u << clusters_per_block);
	for (i = 0; i < clusters_per_block; i++) {
		clust = first_cluster + i;
		if (clust < alloc_offset) {
			fat_entry[i] = 0;
		} else {
			if (McGetFATentry(port, slot, clust - alloc_offset, &fat_entry[i]) != sceMcResSucceed)
				goto fail;
			if ((fat_entry[i] & MC_FAT_INUSE) == 0
			    || (fat_entry[i] < MC_FAT_END && fat_entry[i] > MC_FAT_RESERVED_LIMIT))
				pending_mask &= ~(1 << i);
		}
	}

	for (i = 0; i < clusters_per_block; i++) {
		if ((pending_mask & (1 << i)) != 0) {
			r = mcman_findfree2(port, slot, 1);
			mcman_replacement.cluster[i] = r;
			if (r < 0)
				goto fail;
			mcman_replacement.cluster[i] = r + alloc_offset;
		}
	}

	/* a cluster that links to another of the bad block links to its replacement */
	for (i = 0; i < clusters_per_block; i++) {
		if ((pending_mask & (1 << i)) != 0 && fat_entry[i] != 0) {
			u_int linked_cluster = (fat_entry[i] & ~MC_FAT_INUSE) + alloc_offset;

			if (linked_cluster / clusters_per_block == mcman_replacement.block) {
				int replacement = mcman_replacement.cluster[linked_cluster % clusters_per_block];

				fat_entry[i] = (replacement - alloc_offset) | MC_FAT_INUSE;
			}
		}
	}

	for (i = 0; i < clusters_per_block; i++) {
		if (mcman_replacement.cluster[i] != 0 && fat_entry[i] != 0) {
			if (McSetFATentry(port, slot, mcman_replacement.cluster[i] - alloc_offset, fat_entry[i])
			    != sceMcResSucceed)
				goto fail;
		}
	}

	/* the indirect FAT */
	for (j = 0; j < numifc; j++) {
		if (mcdi->ifc_list[j] / clusters_per_block == mcman_replacement.block) {
			pending_mask &= ~(1 << mcdi->ifc_list[j] % clusters_per_block);
			mcdi->ifc_list[j] =
			    mcman_replacement.cluster[j]; /* NOTE: bug: uses the IFC index as a block offset */
		}
	}

	if (pending_mask == 0)
		goto done;

	/* the clusters of the FAT, listed in the indirect FAT */
	previous_mask = pending_mask;
	for (j = 0; j < fat_length; j++) {
		if (j % mcdi->FATentries_per_cluster == 0) {
			if (McReadCluster(port, slot, mcdi->ifc_list[j / mcdi->FATentries_per_cluster], &mce)
			    != sceMcResSucceed)
				goto fail;
		}
		offset = j % mcdi->FATentries_per_cluster;
		fat_cluster = ((int *)mce->cl_data)[offset];
		if (fat_cluster / clusters_per_block == mcman_replacement.block) {
			pending_mask &= ~(1 << fat_cluster % clusters_per_block);
			((int *)mce->cl_data)[offset] = mcman_replacement.cluster[fat_cluster % clusters_per_block];
			mce->wr_flag = 1;
		}
	}
	if (pending_mask != previous_mask) {
		McFlushCache(port, slot);    /* NOTE: bug: discards the cache even on a flush error */
		mcman_clearcache(port, slot);
	}
	if (pending_mask == 0)
		goto done;

	/* the FAT entries */
	previous_mask = pending_mask;
	for (j = 0; j < mcdi->alloc_end; j++) {
		u_int linked_cluster;

		if (McGetFATentry(port, slot, j, &i) != sceMcResSucceed)
			goto fail;
		linked_cluster = (i & ~MC_FAT_INUSE) + alloc_offset;

		if (linked_cluster / clusters_per_block == mcman_replacement.block) {
			int replacement = mcman_replacement.cluster[linked_cluster % clusters_per_block];

			pending_mask &= ~(1 << (linked_cluster % clusters_per_block));
			if (McSetFATentry(port, slot, j, (replacement - alloc_offset) | MC_FAT_INUSE)
			    != sceMcResSucceed)
				goto fail;
		}
	}
	if (pending_mask != previous_mask)
		McFlushCache(port, slot);
	if (pending_mask == 0)
		goto done;

	/* the first clusters of the entries of every directory, from the root down */
	parent_entry = 1; /* ".." follows "." in each directory */
	dircluster = 0;
	if (McReadDirEntry(port, slot, dircluster, 0, &fse) != sceMcResSucceed)
		goto fail;
	curentry = 2;
	length = fse->length;
	for (;;) {
		if (curentry < length) {
			if (McReadDirEntry(port, slot, dircluster, curentry, &fse) != sceMcResSucceed)
				goto fail;
			cluster = fse->cluster;
			temp = fse->length;
			if ((cluster + alloc_offset) / clusters_per_block == mcman_replacement.block) {
				fse->cluster = mcman_replacement.cluster[(cluster + alloc_offset) % clusters_per_block]
				    - alloc_offset;
				Mc1stCacheEntSetWrFlagOff();
			}
			/* down into a subdirectory, through its entry "." */
			if ((fse->mode & sceMcFileAttrSubdir) != 0) {
				if (McReadDirEntry(port, slot, cluster, 0, &fse) != sceMcResSucceed)
					goto fail;
				if ((fse->mode & sceMcFileAttrSubdir) != 0 && fse->cluster == dircluster
				    && fse->dir_entry == curentry && strcmp(fse->name, ".") == 0) {
					dircluster = cluster;
					curentry = 2;
					length = temp;
					continue;
				}
			}
			curentry++;
		} else {
			/* back up to the parent */
			if (McReadDirEntry(port, slot, dircluster, parent_entry, &fse) != sceMcResSucceed)
				goto fail;
			if ((fse->cluster + alloc_offset) / clusters_per_block == mcman_replacement.block) {
				fse->cluster =
				    mcman_replacement.cluster[(fse->cluster + alloc_offset) % clusters_per_block]
				    - alloc_offset;
				Mc1stCacheEntSetWrFlagOff();
			}
			if (McReadDirEntry(port, slot, fse->cluster, fse->dir_entry, &fse) != sceMcResSucceed)
				goto fail;
			length = fse->length;
			if (McReadDirEntry(port, slot, dircluster, 0, &fse) != sceMcResSucceed)
				goto fail;
			dircluster = fse->cluster;
			curentry = fse->dir_entry + 1;
			if ((fse->cluster + alloc_offset) / clusters_per_block == mcman_replacement.block) {
				fse->cluster =
				    mcman_replacement.cluster[(fse->cluster + alloc_offset) % clusters_per_block]
				    - alloc_offset;
				Mc1stCacheEntSetWrFlagOff();
			}
			if (dircluster == 0 && curentry == parent_entry)
				break;
		}
	}

done:
	for (i = 0; i < clusters_per_block; i++) {
		clust = first_cluster + i;
		if (clust >= alloc_offset) {
			if (McSetFATentry(port, slot, clust - alloc_offset, MC_FAT_BAD) != sceMcResSucceed)
				goto fail;
		}
	}
	McFlushCache(port, slot);    /* NOTE: bug: discards the cache even on a flush error */
	mcman_clearcache(port, slot);
	mcman_replacement.block = 0;

	/* the saved clusters go to their replacements */
	for (i = 0; i < clusters_per_block; i++) {
		if (mcman_replacement.cluster[i] != 0) {
			if (McReadCluster(port, slot, mcdi->backup_block1 * mcdi->clusters_per_block + i, &mce)
			    != sceMcResSucceed)
				goto fail;
			mce->cluster = mcman_replacement.cluster[i];
			mce->wr_flag = 1;
		}
	}
	McFlushCache(port, slot);    /* NOTE: bug: ignores errors writing replacement clusters */

	return mcman_clearsuperblock(port, slot);

fail:
	mcman_replacement.block = 0;
	return sceMcResFailReplace;
}

/* Writes the superblock again, with the current version, from the card's MCDevInfo. */
int mcman_clearsuperblock(int port, int slot)
{
	MCDevInfo *mcdi = &mcman_devinfos[port][slot];
	McCacheEntry *mce;
	int i;

	memset(mcdi->magic, 0, sizeof(mcdi->magic) + sizeof(mcdi->version));
	strcpy(mcdi->magic, SUPERBLOCK_MAGIC);
	strcat(mcdi->magic, SUPERBLOCK_VERSION);

	for (i = 0; i < sizeof(MCDevInfo); i += MCMAN_CLUSTERSIZE) {
		if (McReadCluster(port, slot, i / MCMAN_CLUSTERSIZE, &mce) != sceMcResSucceed)
			return -48;
		mce->wr_flag = 1;
		memcpy(mce->cl_data, (u_char *)mcdi + i, MIN(sizeof(MCDevInfo) - i, MCMAN_CLUSTERSIZE));
	}

	return McFlushCache(port, slot);
}
