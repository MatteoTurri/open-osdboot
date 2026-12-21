/* Each bit represents a zone. The main partition has a reserved area before its bitmap. */
#include <stdio.h>
#include "pfs.h"

#define MARK_ALLOCATED 0
#define MARK_FREE 1
#define WORD_BITS 32
#define MAX_SEARCH_RUN 32 /* cap on the preferred run length, in zones */
#define WORD_MASK (WORD_BITS - 1)
#define MAP_END(map) ((map).full_blocks + ((map).tail_bits != 0))
#define MAP_BYTES(map) ((map).index == (map).full_blocks ? (map).tail_bits / 8 : geometry.block_size)

typedef struct {
	u_int index, word, bit;
	u_int full_blocks, tail_bits;
} pfs_bitmapInfo_t;

static void pfsBitmapSetupInfo(pfs_mount_t *mount, pfs_bitmapInfo_t *map, u_int sub, u_int zone)
{
	u_int size = mount->device->size(mount->fd, sub);
	u_int zones = size >> mount->sector_shift;

	map->index = zone / geometry.bits_per_block;
	map->word = (zone % geometry.bits_per_block) / WORD_BITS;
	map->bit = zone & WORD_MASK;
	map->full_blocks = zones / geometry.bits_per_block;
	map->tail_bits = zones % geometry.bits_per_block;
}

static inline pfs_cache_t *pfsBitmapGetChunk(pfs_mount_t *mount, u_int sub, u_int index)
{
	int error;
	u_int number = (1 << mount->block_shift) + index;

	if (!sub)
		number += PFS_SUPER_SECTOR >> geometry.sector_shift;
	return pfsCacheGetData(mount, sub, number, PFS_CACHE_FLAG_BITMAP, &error);
}

static void pfsBitmapAllocFree(pfs_cache_t *entry, int release, u_int sub, u_int index, u_int word, u_int bit,
    u_int count)
{
	while (entry) {
		u_int *ptr;
		u_int *end = (u_int *)(entry->u.bytes + geometry.block_size);

		for (ptr = entry->u.words + word; ptr < end && count; ptr++, bit = 0) {
			u_int i;
			for (i = bit; i < WORD_BITS && count; i++, count--) {
				if (!release) {
					if (*ptr & (1 << i))
						printf("pfs: error: tried to allocate used block\n");
					*ptr |= 1 << i;
				} else {
					if (!(*ptr & (1 << i)))
						printf("pfs: error: tried to free unused block\n");
					*ptr &= ~(1 << i);
				}
			}
		}
		word = 0;
		pfsCacheMarkDirty(entry);
		pfsCacheFree(entry);
		if (!count)
			break;
		index++;
		entry = pfsBitmapGetChunk(entry->pfsMount, sub, index);
	}
}

static int pfsBitmapAllocZones(pfs_mount_t *mount, pfs_blockinfo_t *run, u_int length)
{
	pfs_bitmapInfo_t map;
	u_int start_bit, start_word, start_block, found;

	start_bit = start_word = start_block = found = 0;
	pfsBitmapSetupInfo(mount, &map, run->sub, run->number);
	for (; map.index < MAP_END(map); map.index++, map.word = 0) {
		pfs_cache_t *entry = pfsBitmapGetChunk(mount, run->sub, map.index);
		int *ptr, *end;

		if (!entry)
			return 0;
		end = (int *)(entry->u.bytes + MAP_BYTES(map));
		for (ptr = (int *)entry->u.data + map.word; ptr < end; ptr++, map.bit = 0) {
			u_int bit;

			for (bit = map.bit; bit < WORD_BITS; bit++) {
				if (!((*ptr >> bit) & 1)) {
					if (!found) {
						start_bit = bit;
						start_word = ptr - (int *)entry->u.data;
						start_block = map.index;
					}
					if (++found == length) {
						run->number = start_block * geometry.bits_per_block
						    + start_word * WORD_BITS + start_bit;
						if (found < run->count)
							run->count = found;
						/* On the main partition the reserved area forces another lookup. */
						if (entry->block != (1 << mount->block_shift) + start_block) {
							pfsCacheFree(entry);
							entry = pfsBitmapGetChunk(mount, run->sub, start_block);
						}
						pfsBitmapAllocFree(entry, MARK_ALLOCATED, run->sub, start_block,
						    start_word, start_bit, run->count);
						return 1;
					}
				} else {
					found = 0;
				}
			}
		}
		pfsCacheFree(entry);
	}
	return 0;
}

int pfsBitmapSearchFreeZone(pfs_mount_t *mount, pfs_blockinfo_t *run, u_int maximum)
{
	int remaining = mount->sub_count + 1;
	u_int length, limit;

	if (run->sub >= remaining)
		run->sub = 0;
	if (run->number)
		remaining++;
	limit = maximum > MAX_SEARCH_RUN ? MAX_SEARCH_RUN : maximum;
	if (limit < run->count)
		limit = run->count;
	while (remaining--) {
		for (length = limit; length; length >>= 1) {
			if (mount->free_by_sub[run->sub] >= length && pfsBitmapAllocZones(mount, run, length)) {
				mount->free_by_sub[run->sub] -= run->count;
				mount->free_zones -= run->count;
				return 0;
			}
		}
		run->number = 0;
		run->sub++;
		if (run->sub == mount->sub_count + 1)
			run->sub = 0;
	}
	return -ENOSPC;
}

u_int pfsBitmapAllocateAdditionalZones(pfs_mount_t *mount, pfs_blockinfo_t *run, u_int count)
{
	pfs_bitmapInfo_t map;
	u_int added = 0;

	pfsBitmapSetupInfo(mount, &map, run->sub, run->number + run->count);
	if (count > MAX_RUN - run->count)
		count = MAX_RUN - run->count;
	for (; map.index < MAP_END(map) && count; map.index++, map.word = 0) {
		pfs_cache_t *entry = pfsBitmapGetChunk(mount, run->sub, map.index);
		u_int *ptr, *end;

		if (!entry)
			break;
		end = (u_int *)(entry->u.bytes + MAP_BYTES(map));
		for (ptr = entry->u.words + map.word; ptr < end && count; ptr++, map.bit = 0) {
			u_int bit;

			for (bit = map.bit; bit < WORD_BITS && count; bit++) {
				if (*ptr & (1 << bit)) {
					pfsCacheFree(entry);
					goto done;
				}
				*ptr |= 1 << bit;
				added++;
				count--;
				pfsCacheMarkDirty(entry);
			}
		}
		pfsCacheFree(entry);
	}
done:
	mount->free_by_sub[run->sub] -= added;
	mount->free_zones -= added;
	return added;
}

void pfsBitmapFreeBlockSegment(pfs_mount_t *mount, pfs_blockinfo_t *run)
{
	pfs_bitmapInfo_t map;
	pfs_cache_t *entry;

	pfsBitmapSetupInfo(mount, &map, run->sub, run->number);
	entry = pfsBitmapGetChunk(mount, run->sub, map.index);
	if (entry) {
		pfsBitmapAllocFree(entry, MARK_FREE, run->sub, map.index, map.word, map.bit, run->count);
		mount->free_by_sub[run->sub] += run->count;
		mount->free_zones += run->count;
	}
}

/* Number of zero bits in each nibble. */
static u_int free_bits[] = { 4, 3, 3, 2, 3, 2, 2, 1, 3, 2, 2, 1, 2, 1, 1, 0 };

u_int pfsBitmapCalcFreeZones(pfs_mount_t *mount, u_int sub)
{
	pfs_bitmapInfo_t map;
	u_int count = 0;

	pfsBitmapSetupInfo(mount, &map, sub, 0);
	for (; map.index < MAP_END(map); map.index++) {
		u_int i, bytes = MAP_BYTES(map);
		pfs_cache_t *entry = pfsBitmapGetChunk(mount, sub, map.index);

		if (entry) {
			u_char *data = entry->u.bytes;

			for (i = 0; i < bytes; i++)
				count += free_bits[data[i] & 15] + free_bits[data[i] >> 4];
			pfsCacheFree(entry);
		}
	}
	return count;
}

void zshow(pfs_mount_t *mount)
{
	pfs_bitmapInfo_t map;
	u_int sub;

	for (sub = 0; sub < mount->sub_count + 1; sub++) {
		u_int bits = geometry.bits_per_block;

		pfsBitmapSetupInfo(mount, &map, sub, 0);
		for (; map.index < MAP_END(map); map.index++) {
			pfs_cache_t *entry = pfsBitmapGetChunk(mount, sub, map.index);
			u_char *data = entry->u.bytes;
			u_int sector, offset = 0;

			if (map.index == map.full_blocks)
				bits = map.tail_bits;
			printf("pfs: %s(), pn %d, bn %d, bitcnt %d\n", __FUNCTION__, sub, map.index, bits);
			for (sector = 0; sector < (u_int)(1 << geometry.sector_shift); sector++) {
				if (offset >= bits / 8)
					break;
				pfsPrintBitmap(data);
				offset += SECTOR_SIZE;
				data += SECTOR_SIZE;
			}
			pfsCacheFree(entry);
		}
	}
}

static inline int zones_to_bytes(int zones)
{
	int extra = (zones % 8 != 0);
	return zones / 8 + extra;
}

static inline int bytes_to_sectors(int bytes)
{
	int extra = (bytes % SECTOR_SIZE != 0);
	return bytes / SECTOR_SIZE + extra;
}

static u_int pfsGetBitmapSizeSectors(u_int shift, u_int sectors)
{
	int zones = sectors / (1U << shift);
	int bytes = zones_to_bytes(zones);
	return bytes_to_sectors(bytes);
}

/* The number of whole zones needed for the bitmap. */
u_int pfsGetBitmapSizeBlocks(u_int shift, u_int sectors)
{
	u_int size = pfsGetBitmapSizeSectors(shift, sectors);
	u_int unit = 1 << shift;

	return size / unit + (size % unit != 0);
}

int pfsFormatSub(pfs_block_device_t *device, int fd, u_int sub, int reserved, u_int shift, u_int fill)
{
	int error = 0;
	u_int size = device->size(fd, sub);
	u_int sector = 1 << shift;
	u_int count = pfsGetBitmapSizeSectors(shift, size);
	pfs_cache_t *entry;

	if ((u_int)reserved > 1)
		sector += PFS_SUPER_SECTOR;
	reserved += pfsGetBitmapSizeBlocks(shift, size);
	entry = pfsCacheAllocClean(&error);
	if (entry) {
		u_int *data = entry->u.words;
		int i;

		for (i = SECTOR_SIZE / sizeof(*data) - 1; i >= 0; i--)
			data[i] = fill;
		i = 0;
		if (reserved > 0) {
			u_int mask = 1;
			u_int *word = data;

			do {
				if (i && !(i & WORD_MASK))
					word++;
				*word |= mask << (i & WORD_MASK);
			} while (++i < reserved);
		}
		for (; count; count--, sector++) {
			error = device->transfer(fd, data, sub, sector, 1, ATA_DIR_WRITE);
			if (error < 0)
				break;
			for (i = SECTOR_SIZE / sizeof(*data) - 1; i >= 0; i--)
				data[i] = fill;
		}
		pfsCacheFree(entry);
	}
	return error;
}
