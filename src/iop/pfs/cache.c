/* Metadata cache. Entries without references stay on the circular free list. */
#include <stdio.h>
#include <sysclib.h>
#include "pfs.h"

static pfs_cache_t *pfsCacheBuf;
static u_int pfsCacheNumBuffers;

static int pfsCacheTransfer(pfs_cache_t *entry, int mode)
{
	pfs_mount_t *mount = entry->pfsMount;
	int result;

	if (!mount->error) {
		result = mount->device->transfer(mount->fd, entry->u.data, entry->sub,
		    entry->block << geometry.sector_shift, 1 << geometry.sector_shift, mode);
		if (!result && mode == ATA_DIR_READ) {
			if ((entry->state.fields.flags & PFS_CACHE_FLAG_SEGD)
			    && entry->u.descriptor->magic != PFS_SEGD_MAGIC)
				result = -EIO;
			if ((entry->state.fields.flags & PFS_CACHE_FLAG_SEGI)
			    && entry->u.descriptor->magic != PFS_SEGI_MAGIC)
				result = -EIO;
			if (entry->state.fields.flags & (PFS_CACHE_FLAG_SEGD | PFS_CACHE_FLAG_SEGI)) {
				if (entry->u.descriptor->checksum != pfsInodeCheckSum(entry->u.words))
					result = -EIO;
			}
		}
		if (result) {
			printf("pfs: error: disk error partition %d, block %d, err %d\n", entry->sub, entry->block,
			    result);
			mount->device->mark_error(mount->fd);
			pfsFsckStat(mount, entry->u.data, PFS_FSCK_STAT_WRITE_ERROR, PFS_MODE_SET_FLAG);
			mount->error = result;
		}
	}
	entry->state.fields.flags &= ~PFS_CACHE_FLAG_DIRTY;    /* NOTE: bug: clears dirty even on failure */
	return mount->error;
}

void pfsCacheFlushAllDirty(pfs_mount_t *mount)
{
	u_int i;

	pfsJournalWrite(mount, pfsCacheBuf + 1, pfsCacheNumBuffers);
	for (i = 1; i < pfsCacheNumBuffers + 1; i++) {
		if (pfsCacheBuf[i].pfsMount == mount && (pfsCacheBuf[i].state.fields.flags & PFS_CACHE_FLAG_DIRTY))
			pfsCacheTransfer(&pfsCacheBuf[i], ATA_DIR_WRITE);
	}
	pfsJournalReset(mount);    /* NOTE: bug: the log is discarded even if a cache write failed */
}

void pfsCacheClose(pfs_mount_t *mount)
{
	u_int i;

	pfsCacheFlushAllDirty(mount);
	for (i = 1; i < pfsCacheNumBuffers + 1; i++)
		if (pfsCacheBuf[i].pfsMount == mount)
			pfsCacheBuf[i].pfsMount = NULL;
}

void pfsCacheMarkClean(pfs_mount_t *mount, u_int sub, u_int start, u_int end)
{
	u_int i;

	for (i = 1; i < pfsCacheNumBuffers + 1; i++) {
		pfs_cache_t *entry = &pfsCacheBuf[i];

		if (entry->pfsMount == mount && entry->sub == sub && entry->block >= start && entry->block < end)
			entry->state.fields.flags &= ~PFS_CACHE_FLAG_DIRTY;
	}
}

#define EMPTY(list) ((list)->link.prev == &(list)->link && (list)->link.prev->next == (list)->link.prev)

static pfs_cache_t *pfsCacheAlloc(pfs_mount_t *mount, u_int sub, u_int block, int flags, int *error)
{
	pfs_cache_t *entry;

	if (EMPTY(pfsCacheBuf)) {
		printf("pfs: error: free buffer list is empty\n");
		*error = -ENOMEM;
		return NULL;
	}
	entry = (pfs_cache_t *)pfsCacheBuf->link.next;
	if (!entry)
		printf("pfs: panic: null pointer allocated\n");
	if (entry->pfsMount && (entry->state.fields.flags & PFS_CACHE_FLAG_DIRTY))
		pfsCacheFlushAllDirty(entry->pfsMount);
	entry->pfsMount = mount;
	entry->sub = sub;
	entry->block = block;
	entry->state.fields.flags = flags & PFS_CACHE_FLAG_MASKTYPE;
	entry->state.fields.nused = 1;
	return (pfs_cache_t *)list_remove(&entry->link);
}

static inline pfs_cache_t *pfsCacheFind(pfs_mount_t *mount, u_int sub, u_int block, int flags)
{
	u_int i;

	for (i = 1; i < pfsCacheNumBuffers + 1; i++) {
		pfs_cache_t *entry = &pfsCacheBuf[i];

		if (entry->pfsMount && entry->pfsMount == mount && entry->block == block && entry->sub == sub) {
			entry->state.fields.flags =
			    (flags & PFS_CACHE_FLAG_MASKTYPE) | (entry->state.fields.flags & PFS_CACHE_FLAG_MASKSTATUS);
			return entry;
		}
	}
	return NULL;
}

pfs_cache_t *pfsCacheGetData(pfs_mount_t *mount, u_int sub, u_int block, int flags, int *error)
{
	pfs_cache_t *entry;

	*error = 0;
	entry = pfsCacheFind(mount, sub, block, flags);
	if (entry) {
		if (!entry->state.fields.nused)
			entry = (pfs_cache_t *)list_remove(&entry->link);
		entry->state.fields.nused++;
	} else {
		entry = pfsCacheAlloc(mount, sub, block, flags, error);
		if (entry && !(flags & PFS_CACHE_FLAG_NOLOAD)) {
			if ((*error = pfsCacheTransfer(entry, ATA_DIR_READ)) < 0) {
				entry->pfsMount = NULL;
				pfsCacheFree(entry);
				entry = NULL;
			}
		}
	}
	return entry;
}

void pfsCacheFree(pfs_cache_t *entry)
{
	if (!entry) {
		printf("pfs: warning: null buffer returned\n");
		return;
	}
	if (!entry->state.fields.nused) {
		printf("pfs: error: unused cache returned\n");
		return;
	}
	entry->state.fields.nused--;
	if (entry->pfsMount) {
		if (!entry->state.fields.nused)
			list_insert(pfsCacheBuf->link.prev, &entry->link);
	} else if (entry->state.fields.nused) {
		printf("pfs: warning: invalidated buffer is in use\n");
	} else {
		list_insert(&pfsCacheBuf->link, &entry->link);
	}
}

pfs_cache_t *pfsCacheUsedAdd(pfs_cache_t *entry)
{
	entry->state.fields.nused++;
	return entry;
}

pfs_cache_t *pfsCacheAllocClean(int *error)
{
	*error = 0;
	return pfsCacheAlloc(NULL, 0, 0, 0, error);
}

int pfsCacheIsFull(void)
{
	return EMPTY(pfsCacheBuf);
}

int pfsCacheInit(u_int count, int size)
{
	u_char *data;
	u_int i;

	if (count > MAX_BUFFERS) {
		printf("pfs: error: number of buffers larger than 127.\n");
		return -EINVAL;
	}
	data = pfsAllocMem(size * count);
	if (!data || !(pfsCacheBuf = pfsAllocMem((count + 1) * sizeof(pfs_cache_t))))
		return -ENOMEM;
	pfsCacheNumBuffers = count;
	memset(pfsCacheBuf, 0, (count + 1) * sizeof(pfs_cache_t));
	pfsCacheBuf->link.prev = pfsCacheBuf->link.next = &pfsCacheBuf->link;
	for (i = 1; i < count + 1; i++) {
		pfsCacheBuf[i].u.data = data;
		list_insert(pfsCacheBuf->link.prev, &pfsCacheBuf[i].link);
		data += size;
	}
	return 0;
}
