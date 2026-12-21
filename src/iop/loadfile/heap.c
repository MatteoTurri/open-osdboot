/* Private heap for ELF headers and section names. Blocks are counted in
 * eight-byte units, including their header. The last header is a sentinel.
 */

#include <kernel.h>
#include <sysmem.h>
#include <stdio.h>
#include "loadfile.h"

typedef struct Block {
	struct Block *next;
	int units;
} Block;

static Block *heap = NULL;
/* the state before the last free */
Block *saved_heap;              /* unused, but part of the layout */
struct BlockInfo {
	Block *block;
	Block *next;
	int units;
};
struct BlockInfo previous;      /* unused, but part of the layout */
struct BlockInfo released;      /* unused, but part of the layout */

void *InitHeap(int type, int size)
{
	Block *end, *first;

	while (size & (sizeof(Block) - 1)) {
		size--;
	}
	CpuDisableIntr();
	heap = AllocSysMemory(ALLOC_LAST, size, NULL);
	CpuEnableIntr();
	first = heap;
	if (!first) {
		printf("memory allocation failed.\n");
		return heap;
	}
	end = (Block *)((char *)first + size) - 1;
	end->next = first;
	end->units = 0;
	first->next = end;
	first->units = (size + sizeof(Block) - 1) / sizeof(Block) - 1;
	return heap;
}

void *HeapAlloc(int size)
{
	Block *p, *prev;
	int units;

	if (!size) {
		return NULL;
	}
	while (size & (sizeof(Block) - 1)) {
		size++;
	}
	units = (size + sizeof(Block) - 1) / sizeof(Block) + 1;
	prev = heap;
	for (p = prev->next;; prev = p, p = p->next) {
		if (p->units >= units) {
			if (p->units == units) {
				prev->next = p->next;
			} else {
				p->units -= units;
				p += p->units;
				p->units = units;
			}
			heap = prev;
			return p + 1;
		}
		if (p == heap) {
			return NULL;
		}
	}
}

void HeapFree(void *ptr)
{
	Block *p;
	Block *block = (Block *)ptr - 1;

	for (p = heap; !(p < block && block < p->next); p = p->next) {
		if (p >= p->next && (p < block || block < p->next)) {
			break;
		}
	}
	released.block = block;
	released.units = block->units;
	released.next = block->next;
	previous.block = p;
	previous.units = p->units;
	previous.next = p->next;
	saved_heap = heap;
	if (block + block->units == p->next && p->next->units) {
		block->units += p->next->units;
		block->next = p->next->next;
	} else {
		block->next = p->next;
	}
	if (p + p->units == block) {
		p->units += block->units;
		p->next = block->next;
	} else {
		p->next = block;
	}
	heap = p;
}
