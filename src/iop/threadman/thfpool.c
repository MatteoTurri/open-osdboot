/* THREADMAN: pools of memory blocks of a fixed size. */

#include <intrman.h>
#include <sysmem.h>
#include <thfpool.h>
#include "thcommon.h"

/* a free block, linked through its first word */
struct fpl_block {
	struct fpl_block *next;
};

struct fpool {
	struct heaptag tag;
	struct event event;
	void *memory;
	struct fpl_block *free;     /* the last free block; the list is a ring */
	int free_blocks;
	int block_size;
	int blocks;
	int mem_size;
};

static void free_block(struct fpool *fpl, struct fpl_block *block);
static struct fpl_block *alloc_block(struct fpool *fpl);

int CreateFpl(struct FplParam *param)
{
	struct fpool *fpl;
	char *mem;
	int block_size;
	int i;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (param->attr & ~(FA_THPRI | FA_MEMBTM))
		return KE_ILLEGAL_ATTR;
	if (param->blockSize == 0 || param->numBlocks == 0)
		return KE_ILLEGAL_MEMSIZE;

	block_size = ((param->blockSize + 3) >> 2) << 2;
	CpuSuspendIntr(&state);
	mem = AllocSysMemory((param->attr & FA_MEMBTM) ? ALLOC_LAST : ALLOC_FIRST, param->numBlocks * block_size, NULL);
	if (mem == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	fpl = heap_alloc(TAG_FPL, sizeof(struct fpool));
	if (fpl == NULL) {
		FreeSysMemory(mem);
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	fpl->memory = mem;
	fpl->block_size = param->blockSize;
	fpl->blocks = param->numBlocks;
	fpl->mem_size = param->numBlocks * block_size;
	fpl->event.attr = param->attr;
	fpl->event.option = param->option;
	list_init(&fpl->event.waiters);
	list_insert(&thctx.fpool, &fpl->tag.queue);
	fpl->free = NULL;
	for (i = 0; i < param->numBlocks; i++) {
		free_block(fpl, (struct fpl_block *)mem);
		mem += block_size;
	}
	CpuResumeIntr(state);
	/* pools are not numbered: their handles carry 0 */
	return MAKE_HANDLE(fpl);
}

int DeleteFpl(int fplid)
{
	struct fpool *fpl;
	struct queue *p;
	struct thread *th;
	int waiters;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_FPLID;
	}
	p = fpl->event.waiters.next;
	while (p != &fpl->event.waiters) {
		th = (struct thread *)p;
		p = p->next;
		th->context->v0 = KE_WAIT_DELETE;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		readyq_insert_back(th);
	}
	waiters = fpl->event.waiter_count;
	FreeSysMemory(fpl->memory);
	list_remove(&fpl->tag.queue);
	heap_free(&fpl->tag);
	if (waiters != 0) {
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return KE_OK;
}

void *AllocateFpl(int fplid)
{
	struct fpool *fpl;
	struct thread *th;
	struct queue *p;
	void *block;
	int state;

	if (QueryIntrContext())
		return (void *)KE_ILLEGAL_CONTEXT;

	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: AllocateFpl KE_CAN_NOT_WAIT\n");
	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid)) {
		CpuResumeIntr(state);
		return (void *)KE_UNKNOWN_FPLID;
	}
	if (fpl->free != NULL) {
		block = alloc_block(fpl);
		CpuResumeIntr(state);
		return block;
	}
	th = thctx.current;
	th->status = THS_WAIT;
	th->wait_type = TSW_FPL;
	th->wait_object = fpl;
	thctx.run_next = NULL;
	fpl->event.waiter_count++;
	if (fpl->event.attr & FA_THPRI) {
		for (p = fpl->event.waiters.next; p != &fpl->event.waiters; p = p->next)
			if (th->priority < ((struct thread *)p)->priority)
				break;
		list_insert(p, &th->tag.queue);
	} else
		list_insert(&fpl->event.waiters, &th->tag.queue);
	return (void *)thread_leave(0, 0, state, 0);
}

void *pAllocateFpl(int fplid)
{
	struct fpool *fpl;
	void *block;
	int state;

	if (QueryIntrContext())
		return (void *)KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid)) {
		CpuResumeIntr(state);
		return (void *)KE_UNKNOWN_FPLID;
	}
	if (fpl->free != NULL) {
		block = alloc_block(fpl);
		CpuResumeIntr(state);
		return block;
	}
	CpuResumeIntr(state);
	return (void *)KE_NO_MEMORY;
}

void *ipAllocateFpl(int fplid)
{
	struct fpool *fpl;

	if (!QueryIntrContext())
		return (void *)KE_ILLEGAL_CONTEXT;

	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid))
		return (void *)KE_UNKNOWN_FPLID;
	if (fpl->free == NULL)
		return (void *)KE_NO_MEMORY;
	return alloc_block(fpl);
}

int FreeFpl(int fplid, void *block)
{
	struct fpool *fpl;
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_FPLID;
	}
	if ((char *)block < (char *)fpl->memory || (char *)block >= (char *)fpl->memory + fpl->mem_size) {
		CpuResumeIntr(state);
		return KE_ILLEGAL_MEMBLOCK;
	}
	if (fpl->event.waiter_count > 0) {
		th = (struct thread *)fpl->event.waiters.next;
		fpl->event.waiter_count--;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		th->context->v0 = (u_int)block;
		return thread_start(th, state);
	}
	free_block(fpl, block);
	CpuResumeIntr(state);
	return KE_OK;
}

static void refer_fpl_status(struct fpool *fpl, struct FplInfo *info)
{
	info->attr = fpl->event.attr;
	info->option = fpl->event.option;
	info->blockSize = fpl->block_size;
	info->numBlocks = fpl->blocks;
	info->freeBlocks = fpl->free_blocks;
	info->numWaitThreads = fpl->event.waiter_count;
}

int ReferFplStatus(int fplid, struct FplInfo *info)
{
	struct fpool *fpl;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_FPLID;
	}
	refer_fpl_status(fpl, info);
	CpuResumeIntr(state);
	return KE_OK;
}

int iReferFplStatus(int fplid, struct FplInfo *info)
{
	struct fpool *fpl;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	fpl = HANDLE_PTR(fplid);
	if (!HANDLE_VALID(fpl, TAG_FPL, fplid))
		return KE_UNKNOWN_FPLID;
	refer_fpl_status(fpl, info);
	return KE_OK;
}

static void free_block(struct fpool *fpl, struct fpl_block *block)
{
	struct fpl_block *last;

	fpl->free_blocks++;
	last = fpl->free;
	if (last == NULL) {
		fpl->free = block;
		block->next = block;
	} else {
		block->next = last->next;
		last->next = block;
		fpl->free = block;
	}
}

/* the first free block; NULL if there is none */
static struct fpl_block *alloc_block(struct fpool *fpl)
{
	struct fpl_block *last;
	struct fpl_block *block;

	if (fpl->free == NULL)
		return NULL;
	fpl->free_blocks--;
	last = fpl->free;
	block = last->next;
	if (last == block)
		last = NULL;
	else
		last->next = block->next;
	fpl->free = last;
	return block;
}
