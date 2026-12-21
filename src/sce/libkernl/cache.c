/* libkernl 2340: data cache maintenance by address range. */

#include <eekernel.h>
#include <eeregs.h>
#include "libkernl_internal.h"

#define DCACHE_WAY_SIZE     0x1000      /* 64 lines of 64 bytes */
#define DCACHE_LINE_SIZE    0x40
#define DCACHE_TAG_MASK     0xfffff000

#define DCACHE_LINE(p) ((u_int)(p) & ~(DCACHE_LINE_SIZE - 1))

/* Bit 0 of the index selects the way. TagLo supplies the physical page. */
#define DCACHE_INDEX_OP(op, way, index) \
    __asm__ volatile("sync; cache " op ", " #way "(%0); sync" : : "r"(index))
#define LOAD_TAG "0x10"
#define WRITEBACK_INVALIDATE "0x14"
#define INVALIDATE "0x16"

#define READ_LINE_TAG(tag, way, index) \
    { \
        DCACHE_INDEX_OP(LOAD_TAG, way, index); \
        __asm__ volatile("mfc0 %0, $28" : "=r"(tag)); \
        (tag) = ((tag) & DCACHE_TAG_MASK) + (index); \
    }

/* Writes back and invalidates lines in both ways, including the line at end. */
static void _sceSDC(u_int start, u_int end)
{
	int i;
	u_int tag;

	for (i = 0; i < DCACHE_WAY_SIZE; i += DCACHE_LINE_SIZE) {
		READ_LINE_TAG(tag, 0, i);
		if (tag >= start && tag <= end) {
			DCACHE_INDEX_OP(WRITEBACK_INVALIDATE, 0, i);
		}
		READ_LINE_TAG(tag, 1, i);
		if (tag >= start && tag <= end) {
			DCACHE_INDEX_OP(WRITEBACK_INVALIDATE, 1, i);
		}
		__asm__ volatile("sync");
	}
}

void SyncDCache(void *start, void *end)
{
	int eie;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		DI();
	}
	_sceSDC(DCACHE_LINE(start), DCACHE_LINE(end));
	if (eie) {
		EI();
	}
}

void iSyncDCache(void *start, void *end)
{
	_sceSDC(DCACHE_LINE(start), DCACHE_LINE(end));
}

/* Same walk as _sceSDC, but the lines are dropped without write-back. */
static void _sceIDC(u_int start, u_int end)
{
	int i;
	u_int tag;

	for (i = 0; i < DCACHE_WAY_SIZE; i += DCACHE_LINE_SIZE) {
		READ_LINE_TAG(tag, 0, i);
		if (tag >= start && tag <= end) {
			DCACHE_INDEX_OP(INVALIDATE, 0, i);
		}
		READ_LINE_TAG(tag, 1, i);
		if (tag >= start && tag <= end) {
			DCACHE_INDEX_OP(INVALIDATE, 1, i);
		}
		__asm__ volatile("sync");
	}
}

void InvalidDCache(void *start, void *end)
{
	int eie;

	READ_STATUS(eie);
	eie &= STATUS_EIE;
	if (eie) {
		DI();
	}
	_sceIDC(DCACHE_LINE(start), DCACHE_LINE(end));
	if (eie) {
		EI();
	}
}

void iInvalidDCache(void *start, void *end)
{
	_sceIDC(DCACHE_LINE(start), DCACHE_LINE(end));
}
