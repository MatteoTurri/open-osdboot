/* THREADMAN: semaphores. */

#include <intrman.h>
#include <sysmem.h>
#include <thsemap.h>
#include "thcommon.h"

struct semaphore {
	struct heaptag tag;
	struct event event;
	int count;
	int max_count;
	int init_count;
};

int CreateSema(struct SemaParam *param)
{
	struct semaphore *sema;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (param->attr & ~(SA_THPRI | SA_IHTHPRI))
		return KE_ILLEGAL_ATTR;

	CpuSuspendIntr(&state);
	sema = heap_alloc(TAG_SEMA, sizeof(struct semaphore));
	if (sema == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	sema->tag.id = ++thctx.sema_id;
	sema->event.attr = param->attr;
	sema->event.option = param->option;
	sema->init_count = sema->count = param->initCount;
	sema->max_count = param->maxCount;
	list_init(&sema->event.waiters);
	list_insert(&thctx.semaphore, &sema->tag.queue);
	CpuResumeIntr(state);
	return MAKE_HANDLE(sema);
}

int DeleteSema(int semid)
{
	struct semaphore *sema;
	struct queue *p;
	struct thread *th;
	int waiters;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_SEMID;
	}
	p = sema->event.waiters.next;
	while (p != &sema->event.waiters) {
		th = (struct thread *)p;
		p = p->next;
		th->context->v0 = KE_WAIT_DELETE;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		readyq_insert_back(th);
	}
	waiters = sema->event.waiter_count;
	list_remove(&sema->tag.queue);
	heap_free(&sema->tag);
	if (waiters != 0) {
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return KE_OK;
}

int SignalSema(int semid)
{
	struct semaphore *sema;
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_SEMID;
	}
	if (sema->event.waiter_count == 0) {
		if (sema->count < sema->max_count) {
			sema->count++;
			CpuResumeIntr(state);
			return KE_OK;
		}
		CpuResumeIntr(state);
		return KE_SEMA_OVF;
	}
	th = (struct thread *)sema->event.waiters.next;
	sema->event.waiter_count--;
	list_remove(&th->tag.queue);
	th->status = THS_READY;
	return thread_start(th, state);
}

int iSignalSema(int semid)
{
	struct semaphore *sema;
	struct thread *th;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid))
		return KE_UNKNOWN_SEMID;
	if (sema->event.waiter_count == 0) {
		if (sema->count < sema->max_count) {
			sema->count++;
			return KE_OK;
		}
		return KE_SEMA_OVF;
	}
	th = (struct thread *)sema->event.waiters.next;
	sema->event.waiter_count--;
	list_remove(&th->tag.queue);
	th->status = THS_READY;
	th->context->v0 = KE_OK;
	readyq_insert_back(th);
	thctx.run_next = NULL;
	return KE_OK;
}

int WaitSema(int semid)
{
	struct semaphore *sema;
	struct thread *th;
	struct queue *p;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: WaitSema KE_CAN_NOT_WAIT\n");
	check_thread_stack();
	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_SEMID;
	}
	if (sema->count > 0) {
		sema->count--;
		CpuResumeIntr(state);
		return KE_OK;
	}
	th = thctx.current;
	th->status = THS_WAIT;
	th->wait_type = TSW_SEMA;
	th->wait_object = sema;
	thctx.run_next = NULL;
	sema->event.waiter_count++;
	if (sema->event.attr & SA_THPRI) {
		for (p = sema->event.waiters.next; p != &sema->event.waiters; p = p->next)
			if (th->priority < ((struct thread *)p)->priority)
				break;
		list_insert(p, &th->tag.queue);
	} else
		list_insert(&sema->event.waiters, &th->tag.queue);
	return thread_leave(0, 0, state, 0);
}

int PollSema(int semid)
{
	struct semaphore *sema;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_SEMID;
	}
	if (sema->count > 0) {
		sema->count--;
		CpuResumeIntr(state);
		return KE_OK;
	}
	CpuResumeIntr(state);
	return KE_SEMA_ZERO;
}

static void refer_sema_status(struct semaphore *sema, struct SemaInfo *info)
{
	info->attr = sema->event.attr;
	info->currentCount = sema->count;
	info->maxCount = sema->max_count;
	info->initCount = sema->init_count;
	info->numWaitThreads = sema->event.waiter_count;
	info->option = sema->event.option;
}

int ReferSemaStatus(int semid, struct SemaInfo *info)
{
	struct semaphore *sema;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_SEMID;
	}
	refer_sema_status(sema, info);
	CpuResumeIntr(state);
	return KE_OK;
}

int iReferSemaStatus(int semid, struct SemaInfo *info)
{
	struct semaphore *sema;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	sema = HANDLE_PTR(semid);
	if (!HANDLE_VALID(sema, TAG_SEMA, semid))
		return KE_UNKNOWN_SEMID;
	refer_sema_status(sema, info);
	return KE_OK;
}
