/*
 * Linux partitions on the HDD: the partition list of each drive, sector
 * reads through the HDD driver into the IOP heap, and a small cache of
 * disk blocks on top of them.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <eekernel.h>
#include <sifdev.h>
#include <sifrpc.h>
#include "fio.h"
#include "boot/cpu.h"
#include "boot/dbg.h"
#include "boot/util.h"

#ifdef HDD_DEBUG
#define DPRINTF(args)   dbg_printf args
#else
#define DPRINTF(args)   do { } while (0)
#endif

enum hdd_state {
	HDD_UNKNOWN = -1,
	HDD_NODRIVE,
	HDD_LISTED          /* all main partitions recorded in hdd_parts */
};

#define HDD_SET_STATE(unit, s) \
    do { hdd_state[unit] = (s); } while (0)

#define BCACHE_NBUF     32
#define BCACHE_BUFSIZE  0x1000

/* A partition name, on the list of its drive. */
struct hdd_part {
	struct hdd_part *next;
	char *name;
};

/* Free cache blocks form a circular list, with the next victim at the head. */
static struct bcache bcache_head;
static struct bcache bcache_bufs[BCACHE_NBUF];
static char bcache_data[BCACHE_NBUF][BCACHE_BUFSIZE] __attribute__((aligned(EE_CACHE_LINE_SIZE)));

enum hdd_state hdd_state[HDD_NUNITS] = { HDD_UNKNOWN, HDD_UNKNOWN };
char hdd_name[0x38] = "hddX:__linux.XX";

#define HDD_MAXSUB      64      /* sub-partitions after the main one */
#define HDD_XFERMAX     64      /* sectors moved by one HIOCXFER */
#define HDD_XFER_READ   0       /* hdd_xfer.mode */

/* the sectors reserved at the start of a main partition and of a sub-partition */
#define HDD_MAIN_RESERVED 0x2000
#define HDD_SUB_RESERVED 8

/* st_attr of a partition: a sub-partition, listed with its main one */
#define APA_FLAG_SUB    1

#define HIOCNSUB        0x6803
#define HIOCXFER        0x6832
#define HIOCGETSIZE     0x6833

/* HIOCXFER moves sectors between one partition and IOP memory. */
struct hdd_xfer {
	u_int sub;              /* 0: the main partition */
	u_int sector;           /* relative to the start of that partition */
	u_int size;             /* in sectors */
	int mode;               /* HDD_XFER_READ */
	u_int buf;              /* IOP address */
};

/* Sizes in sectors of the main partition (0) and of its sub-partitions. */
int hdd_size[HDD_MAXSUB + 1] __attribute__((aligned(EE_CACHE_LINE_SIZE))) = { 0 };
static int hdd_nsub;
static void *hdd_iopbuf;
/* Partition-relative start and sector count of the read-ahead buffer. */
static int hdd_cache_lbn;
static int hdd_cache_n;
static struct hdd_xfer hdd_xfer;
static struct hdd_part hdd_parts[HDD_NUNITS];

static int hdd_lookuppart(int dev)
{
	struct hdd_part *p;
	int unit;

	unit = FIO_UNIT(dev);
	sprintf(hdd_name, "__linux.%d", FIO_PART(dev));
	for (p = hdd_parts[unit].next; p != NULL; p = p->next) {
		if (strcmp(p->name, hdd_name) == 0) {
			return 0;
		}
	}
	return -1;
}

#if OSDBOOT_DEBUG
/* Shows how many partitions of the drive are listed, and the names of the
   system ones, the last read first. */
static void hdd_log_parts(int unit)
{
	struct hdd_part *p;
	char list[160];
	int n;

	n = 0;
	list[0] = '\0';
	for (p = hdd_parts[unit].next; p != NULL; p = p->next) {
		n++;
		if (strncmp(p->name, "__", 2) == 0 && strlen(list) + strlen(p->name) + 2 < sizeof(list)) {
			strcat(list, " ");
			strcat(list, p->name);
		}
	}
	dbg_printf("hdd_findpart: %d partitions read,%s\n", n, list);
}
#endif

/* Returns 0 if the requested Linux partition exists. Each partition costs a
   disk read, so the list of the drive is read only up to the requested one:
   it is read whole, once, when a partition is missing. */
int hdd_findpart(int dev)
{
	struct sce_dirent de;
	struct hdd_part *p;
	char *name;
	int unit;
	int fd;
	int found;

	unit = FIO_UNIT(dev);
	if (hdd_state[unit] == HDD_NODRIVE) {
		return -1;
	}
	if (hdd_lookuppart(dev) == 0) {
		return 0;
	}
	if (hdd_state[unit] == HDD_LISTED) {
		return -1;
	}
	/* start again from an empty list */
	while ((p = hdd_parts[unit].next) != NULL) {
		hdd_parts[unit].next = p->next;
		free(p->name);
		free(p);
	}
	sprintf(hdd_name, "hdd%d:", unit);
	fd = sceDopen(hdd_name);
#if OSDBOOT_DEBUG
	/* not DPRINTF: HDD_DEBUG would also trace every block read */
	ioplog_show();
	dbg_printf("hdd_findpart: dopen %s %d\n", hdd_name, fd);
#endif
	if (fd < 0) {
		HDD_SET_STATE(unit, HDD_NODRIVE);
		return -1;
	}
	sprintf(hdd_name, "__linux.%d", FIO_PART(dev));
	found = 0;
	while (!found && sceDread(fd, &de) > 0) {
		if (de.d_stat.st_attr & APA_FLAG_SUB) {
			continue;
		}
		name = strdup(de.d_name);
		p = malloc(sizeof(*p));
		p->name = name;
		p->next = hdd_parts[unit].next;
		hdd_parts[unit].next = p;
		found = strcmp(name, hdd_name) == 0;
	}
	sceDclose(fd);
	if (!found) {
		HDD_SET_STATE(unit, HDD_LISTED);
	}
#if OSDBOOT_DEBUG
	ioplog_show();
	hdd_log_parts(unit);
	if (!found) {
		dbg_printf("hdd_findpart: no %s\n", hdd_name);
	}
#endif
	return found ? 0 : -1;
}

/* Allocates the IOP transfer buffer once and reads the partition layout of fd. */
int hdd_prepare(int fd)
{
	int i;

	if (hdd_iopbuf == NULL) {
		if (sceSifInitIopHeap() != 0) {
			dbg_printf("sceSifInitIopHeap() failed\n");
		}
		hdd_iopbuf = sceSifAllocIopHeap(HDD_XFERMAX * HDD_SECTOR_SIZE);
	}
	hdd_cache_n = 0;
	hdd_nsub = sceIoctl2(fd, HIOCNSUB, NULL, 0, NULL, 0);
	for (i = 0; i <= hdd_nsub; i++) {
		hdd_size[i] = sceIoctl2(fd, HIOCGETSIZE, &i, sizeof(i), NULL, 0);
	}
	return 0;
}

/* Maps a logical sector across the main partition and its sub-partitions,
   skipping their reserved areas. rest includes the requested sector. */
static int hdd_mapsector(int lbn, int *pn, int *rest)
{
	int start;
	int i;

	*pn = 0;
	if (lbn < hdd_size[0] - HDD_MAIN_RESERVED) {
		*rest = hdd_size[0] - lbn - HDD_MAIN_RESERVED;
		return lbn + HDD_MAIN_RESERVED;
	}
	start = hdd_size[0] - HDD_MAIN_RESERVED;
	for (i = 1; i <= HDD_MAXSUB; i++) {
		if (lbn < start + hdd_size[i] - HDD_SUB_RESERVED) {
			*pn = i;
			*rest = start + hdd_size[i] - lbn - HDD_SUB_RESERVED;
			return lbn - start + HDD_SUB_RESERVED;
		}
		start += hdd_size[i] - HDD_SUB_RESERVED;
	}
	return -1;
}

/* Reads whole sectors only, with up to HDD_XFERMAX sectors of read-ahead. */
int hdd_read(int fd, void *buf, int sector, int size)
{
	sceSifReceiveData rd;
	int pn;
	int rest;
	int lbn;
	int off;
	int ret;
	int count;

	for (count = size / HDD_SECTOR_SIZE; count > 0; count -= rest) {
		lbn = hdd_mapsector(sector, &pn, &rest);
		DPRINTF(("hdd_read: sector %u -> pn %d, lbn %u, rest %d\n", sector, pn, lbn, rest));
		if (lbn < hdd_cache_lbn
		    || lbn >= hdd_cache_lbn + hdd_cache_n) { /* NOTE: bug: ignores the partition number */
			hdd_cache_lbn = lbn;
			hdd_cache_n = rest > HDD_XFERMAX ? HDD_XFERMAX : rest;
			hdd_xfer.sub = pn;
			hdd_xfer.sector = lbn;
			hdd_xfer.size = hdd_cache_n;
			hdd_xfer.mode = HDD_XFER_READ;
			hdd_xfer.buf = (u_int)hdd_iopbuf;
			ret = sceIoctl2(fd, HIOCXFER, &hdd_xfer, sizeof(hdd_xfer), NULL, 0);
			if (ret < 0) {
				hdd_cache_n = 0;
				dbg_printf("hddread: fd=%d, lbn=%u, pn=%d, plbn=%u, rest=%d\n", fd, sector, pn, lbn,
				    rest);
				dbg_printf("sceIoctl2(HIOCXFER) failed, errno=%d sector=%u\n", -ret, hdd_cache_lbn);
				return -1;
			}
		}
		off = lbn - hdd_cache_lbn;
		rest = hdd_cache_n - off;
		rest = count < rest ? count : rest;
		FlushCache(WRITEBACK_DCACHE);
		DPRINTF(("hdd_read: %d sectors from cache offset %d\n", rest, off));
		if (sceSifGetOtherData(&rd, (char *)hdd_iopbuf + off * HDD_SECTOR_SIZE, buf, rest * HDD_SECTOR_SIZE, 0)
		    < 0) {
			dbg_printf("sceSifGetOtherData() failed\n");
		}
		sector += rest;
		buf = (char *)buf + rest * HDD_SECTOR_SIZE;
	}
	return 0;
}

#define BCACHE_REMOVE(cb) do {                  \
        (cb)->prev->next = (cb)->next;          \
        (cb)->next->prev = (cb)->prev;          \
        (cb)->next = (cb)->prev = NULL;         \
    } while (0)

#define BCACHE_ADD_TAIL(cb) do {                \
        struct bcache *p = bcache_head.prev;    \
        (cb)->prev = p;                         \
        (cb)->next = &bcache_head;              \
        p->next = (cb);                         \
        bcache_head.prev = (cb);                \
    } while (0)

#define BCACHE_ADD_HEAD(cb) do {                \
        struct bcache *p = bcache_head.next;    \
        (cb)->next = p;                         \
        (cb)->prev = &bcache_head;              \
        p->prev = (cb);                         \
        bcache_head.next = (cb);                \
    } while (0)

/* Sets the cache up for blocks of the given size on fd, all empty. */
int bcache_init(int fd, int size)
{
	int i;

	bcache_head.next = bcache_head.prev = &bcache_head;
	for (i = 0; i < BCACHE_NBUF; i++) {
		bcache_bufs[i].fd = fd;
		bcache_bufs[i].size = size;
		bcache_bufs[i].data = bcache_data[i];
		bcache_bufs[i].blk = -1;
		BCACHE_ADD_TAIL(&bcache_bufs[i]);
	}
	return 0;
}

void bcache_flush(void)
{
	int i;

	for (i = 0; i < BCACHE_NBUF; i++) {
		bcache_bufs[i].fd = -1;
		bcache_bufs[i].size = -1;
		bcache_bufs[i].blk = -1;
	}
}

/* Takes a block off the list, reading it in if it is not cached. */
struct bcache *bcache_get(int blk)
{
	struct bcache *cb;

	if (bcache_head.next == &bcache_head) {
		return NULL;
	}
	for (cb = bcache_head.prev; cb != &bcache_head; cb = cb->prev) {
		if (cb->blk == blk) {
			BCACHE_REMOVE(cb);
			return cb;
		}
	}
	cb = bcache_head.next;
	BCACHE_REMOVE(cb);
	cb->blk = blk;
	hdd_read(cb->fd, cb->data, blk * (cb->size / HDD_SECTOR_SIZE), cb->size);
	return cb;
}

/* Gives a block back to the list: at the head, it is the next one reused. */
void bcache_put(struct bcache *cb, int front)
{
	if (front == BCACHE_KEEP) {
		BCACHE_ADD_TAIL(cb);
	} else {
		BCACHE_ADD_HEAD(cb);
	}
}
