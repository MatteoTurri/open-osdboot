/* THREADMAN: the memory of the kernel's objects. */

#include <sysclib.h>
#include <heaplib.h>
#include "thcommon.h"

/* a zeroed object of size bytes, of the kind tag; NULL if there is no memory */
void *heap_alloc(u_int tag, u_int size)
{
	struct heaptag *p;

	p = AllocHeapMemory(thctx.heap, size);
	if (p != NULL) {
		memset(p, 0, size);
		p->tag = tag;
	}
	return p;
}

int heap_free(struct heaptag *p)
{
	p->tag = 0;
	return FreeHeapMemory(thctx.heap, p);
}
