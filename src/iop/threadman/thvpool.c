/* THREADMAN: pools of memory blocks of any size. */

#include <intrman.h>
#include <sysmem.h>
#include <heaplib.h>
#include <thvpool.h>
#include "thcommon.h"

struct vpool {
	struct heaptag tag;
	struct event event;
	void *heap;
	int size;               /* what the heap had free when it was made */
};

int CreateVpl(struct VplParam *param)
{
	struct vpool *vpl;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (param->attr & ~(VA_THPRI | VA_MEMBTM))
		return KE_ILLEGAL_ATTR;
	if (param->size == 0)
		return KE_ILLEGAL_MEMSIZE;

	CpuSuspendIntr(&state);
	vpl = heap_alloc(TAG_VPL, sizeof(struct vpool));
	if (vpl == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	vpl->heap = CreateHeap(param->size, (param->attr & VA_MEMBTM) ? HEAP_ALLOC_LAST : 0);
	vpl->size = HeapTotalFreeSize(vpl->heap); /* NOTE: bug: CreateHeap can fail */
	vpl->event.attr = param->attr;
	vpl->event.option = param->option;
	list_init(&vpl->event.waiters);
	list_insert(&thctx.vpool, &vpl->tag.queue);
	CpuResumeIntr(state);
	/* pools are not numbered: their handles carry 0 */
	return MAKE_HANDLE(vpl);
}

int DeleteVpl(int vplid)
{
	struct vpool *vpl;
	struct queue *p;
	struct thread *th;
	int waiters;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_VPLID;
	}
	p = vpl->event.waiters.next;
	while (p != &vpl->event.waiters) {
		th = (struct thread *)p;
		p = p->next;
		th->context->v0 = KE_WAIT_DELETE;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		readyq_insert_back(th);
	}
	waiters = vpl->event.waiter_count;
	DeleteHeap(vpl->heap);
	list_remove(&vpl->tag.queue);
	heap_free(&vpl->tag);
	if (waiters != 0) {
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return KE_OK;
}

void *AllocateVpl(int vplid, int size)
{
	struct vpool *vpl;
	struct thread *th;
	struct queue *p;
	void *block;
	int state;

	if (QueryIntrContext())
		return (void *)KE_ILLEGAL_CONTEXT;

	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: AllocateVpl KE_CAN_NOT_WAIT\n");
	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid)) {
		CpuResumeIntr(state);
		return (void *)KE_UNKNOWN_VPLID;
	}
	if (size == 0 || vpl->size < size) {
		CpuResumeIntr(state);
		return (void *)KE_ILLEGAL_MEMSIZE;
	}
	block = AllocHeapMemory(vpl->heap, size);
	if (block != NULL) {
		CpuResumeIntr(state);
		return block;
	}
	th = thctx.current;
	th->status = THS_WAIT;
	th->wait_type = TSW_VPL;
	th->wait_object = vpl;
	thctx.run_next = NULL;
	vpl->event.waiter_count++;
	if (vpl->event.attr & VA_THPRI) {
		for (p = vpl->event.waiters.next; p != &vpl->event.waiters; p = p->next)
			if (th->priority < ((struct thread *)p)->priority)
				break;
		list_insert(p, &th->tag.queue);
	} else
		list_insert(&vpl->event.waiters, &th->tag.queue);
	/* the size stays the value it returns until FreeVpl gives it a block */
	return (void *)thread_leave(size, 0, state, 0);
}

void *pAllocateVpl(int vplid, int size)
{
	struct vpool *vpl;
	void *block;
	int state;

	if (QueryIntrContext())
		return (void *)KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid)) {
		CpuResumeIntr(state);
		return (void *)KE_UNKNOWN_VPLID;
	}
	if (size == 0 || vpl->size < size) {
		CpuResumeIntr(state);
		return (void *)KE_ILLEGAL_MEMSIZE;
	}
	block = AllocHeapMemory(vpl->heap, size);
	if (block != NULL) {
		CpuResumeIntr(state);
		return block;
	}
	CpuResumeIntr(state);
	return (void *)KE_NO_MEMORY;
}

void *ipAllocateVpl(int vplid, int size)
{
	struct vpool *vpl;
	void *block;

	if (!QueryIntrContext())
		return (void *)KE_ILLEGAL_CONTEXT;

	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid))
		return (void *)KE_UNKNOWN_VPLID;
	block = AllocHeapMemory(vpl->heap, size);
	if (block != NULL)
		return block;
	return (void *)KE_NO_MEMORY;
}

int FreeVpl(int vplid, void *block)
{
	struct vpool *vpl;
	struct thread *th;
	void *p;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_FPLID;    /* NOTE: bug: the error of a fixed-size pool */
	}
	if (FreeHeapMemory(vpl->heap, block) < 0) {
		CpuResumeIntr(state);
		return KE_ERROR;
	}
	if (vpl->event.waiter_count > 0) {
		th = (struct thread *)vpl->event.waiters.next;
		p = AllocHeapMemory(vpl->heap, th->context->v0);
		if (p != NULL) {
			vpl->event.waiter_count--;
			list_remove(&th->tag.queue);
			th->status = THS_READY;
			th->context->v0 = (u_int)p;
			return thread_start(th, state);
		}
	}
	CpuResumeIntr(state);
	return KE_OK;
}

static void refer_vpl_status(struct vpool *vpl, struct VplInfo *info)
{
	info->attr = vpl->event.attr;
	info->option = vpl->event.option;
	info->size = vpl->size;
	info->freeSize = HeapTotalFreeSize(vpl->heap);
	info->numWaitThreads = vpl->event.waiter_count;
}

int ReferVplStatus(int vplid, struct VplInfo *info)
{
	struct vpool *vpl;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_VPLID;
	}
	refer_vpl_status(vpl, info);
	CpuResumeIntr(state);
	return KE_OK;
}

int iReferVplStatus(int vplid, struct VplInfo *info)
{
	struct vpool *vpl;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	vpl = HANDLE_PTR(vplid);
	if (!HANDLE_VALID(vpl, TAG_VPL, vplid))
		return KE_UNKNOWN_VPLID;
	refer_vpl_status(vpl, info);
	return KE_OK;
}
