/* THREADMAN: event flags. */

#include <intrman.h>
#include <sysmem.h>
#include <thevent.h>
#include "thcommon.h"

struct event_flag {
	struct heaptag tag;
	struct event event;
	u_int bits;
	u_int init_bits;
};

int CreateEventFlag(struct EventFlagParam *param)
{
	struct event_flag *evf;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (param->attr & ~EA_MULTI)
		return KE_ILLEGAL_ATTR;

	CpuSuspendIntr(&state);
	evf = heap_alloc(TAG_EVF, sizeof(struct event_flag));
	if (evf == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	evf->tag.id = ++thctx.evflag_id;
	evf->event.attr = param->attr;
	evf->event.option = param->option;
	evf->bits = param->initPattern;
	evf->init_bits = param->initPattern;
	list_init(&evf->event.waiters);
	list_insert(&thctx.event_flag, &evf->tag.queue);
	CpuResumeIntr(state);
	return MAKE_HANDLE(evf);
}

int DeleteEventFlag(int evfid)
{
	struct event_flag *evf;
	struct queue *p;
	struct thread *th;
	int waiters;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_EVFID;
	}
	p = evf->event.waiters.next;
	while (p != &evf->event.waiters) {
		th = (struct thread *)p;
		p = p->next;
		th->context->v0 = KE_WAIT_DELETE;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		readyq_insert_back(th);
	}
	waiters = evf->event.waiter_count;
	list_remove(&evf->tag.queue);
	heap_free(&evf->tag);
	if (waiters != 0) {
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return KE_OK;
}

/*
 * A thread waiting on the flag passed the address for the bits that released
 * it to thread_leave(), which keeps it as the value the wait returns: the
 * bits are stored there and the wait returns KE_OK.
 */
int SetEventFlag(int evfid, u_long bitpattern)
{
	struct event_flag *evf;
	struct queue *p;
	struct thread *th;
	struct thread *woken = NULL;
	u_long *resultpat;
	int match;
	int count;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_EVFID;
	}
	if (bitpattern == 0) {
		CpuResumeIntr(state);
		return KE_OK;
	}
	evf->bits |= bitpattern;
	count = 0;
	p = evf->event.waiters.next;
	while (p != &evf->event.waiters) {
		if (evf->bits == 0)
			break;
		th = (struct thread *)p;
		p = p->next;
		bitpattern = th->event_bits;
		if (th->event_mode & WEF_OR)
			match = evf->bits & bitpattern;
		else
			match = (evf->bits & bitpattern) == bitpattern;
		if (match) {
			resultpat = (u_long *)th->context->v0;
			th->context->v0 = KE_OK;
			if (resultpat != NULL)
				*resultpat = evf->bits;
			if (th->event_mode & WEF_CLEAR)
				evf->bits = 0;
			evf->event.waiter_count--;
			list_remove(&th->tag.queue);
			th->status = THS_READY;
			readyq_insert_back(th);
			count++;
			woken = th;
		}
	}
	if (count == 1) {
		readyq_remove(woken, woken->priority);
		return thread_start(woken, state);
	}
	if (count > 0) {
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return KE_OK;
}

int iSetEventFlag(int evfid, u_long bitpattern)
{
	struct event_flag *evf;
	struct queue *p;
	struct thread *th;
	u_long *resultpat;
	int match;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid))
		return KE_UNKNOWN_EVFID;
	if (bitpattern == 0)
		return KE_OK;
	evf->bits |= bitpattern;
	p = evf->event.waiters.next;
	while (p != &evf->event.waiters) {
		if (evf->bits == 0)
			break;
		th = (struct thread *)p;
		p = p->next;
		bitpattern = th->event_bits;
		if (th->event_mode & WEF_OR)
			match = evf->bits & bitpattern;
		else
			match = (evf->bits & bitpattern) == bitpattern;
		if (match) {
			resultpat = (u_long *)th->context->v0;
			th->context->v0 = KE_OK;
			if (resultpat != NULL)
				*resultpat = evf->bits;
			if (th->event_mode & WEF_CLEAR)
				evf->bits = 0;
			evf->event.waiter_count--;
			list_remove(&th->tag.queue);
			th->status = THS_READY;
			readyq_insert_back(th);
			thctx.run_next = NULL;
		}
	}
	return KE_OK;
}

int ClearEventFlag(int evfid, u_long bitpattern)
{
	struct event_flag *evf;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_EVFID;
	}
	evf->bits &= bitpattern;
	CpuResumeIntr(state);
	return KE_OK;
}

int iClearEventFlag(int evfid, u_long bitpattern)
{
	struct event_flag *evf;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid))
		return KE_UNKNOWN_EVFID;
	evf->bits &= bitpattern;
	return KE_OK;
}

int WaitEventFlag(int evfid, u_long bitpattern, int waitmode, u_long *resultpat)
{
	struct event_flag *evf;
	int match;
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (waitmode & ~(WEF_OR | WEF_CLEAR))
		return KE_ILLEGAL_MODE;
	if (bitpattern == 0)
		return KE_EVF_ILPAT;

	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: WaitEventFlag KE_CAN_NOT_WAIT\n");
	check_thread_stack();
	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_EVFID;
	}
	if (!(evf->event.attr & EA_MULTI) && evf->event.waiter_count > 0) {
		CpuResumeIntr(state);
		return KE_EVF_MULTI;
	}
	if (waitmode & WEF_OR)
		match = evf->bits & bitpattern;
	else
		match = (evf->bits & bitpattern) == bitpattern;
	if (match) {
		if (resultpat != NULL)
			*resultpat = evf->bits;
		if (waitmode & WEF_CLEAR)
			evf->bits = 0;
		CpuResumeIntr(state);
		return KE_OK;
	}
	th = thctx.current;
	th->status = THS_WAIT;
	th->wait_type = TSW_EVENTFLAG;
	th->wait_object = evf;
	th->event_bits = bitpattern;
	th->event_mode = waitmode;
	thctx.run_next = NULL;
	evf->event.waiter_count++;
	list_insert(&evf->event.waiters, &th->tag.queue);
	return thread_leave((int)resultpat, 0, state, 0);
}

int PollEventFlag(int evfid, u_long bitpattern, int waitmode, u_long *resultpat)
{
	struct event_flag *evf;
	int match;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (waitmode & ~(WEF_OR | WEF_CLEAR))
		return KE_ILLEGAL_MODE;
	if (bitpattern == 0)
		return KE_EVF_ILPAT;

	CpuSuspendIntr(&state);
	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_EVFID;
	}
	if (!(evf->event.attr & EA_MULTI) && evf->event.waiter_count > 0) {
		CpuResumeIntr(state);
		return KE_EVF_MULTI;
	}
	if (waitmode & WEF_OR)
		match = evf->bits & bitpattern;
	else
		match = (evf->bits & bitpattern) == bitpattern;
	if (match) {
		if (resultpat != NULL)
			*resultpat = evf->bits;
		if (waitmode & WEF_CLEAR)
			evf->bits = 0;
		CpuResumeIntr(state);
		return KE_OK;
	}
	CpuResumeIntr(state);
	return KE_EVF_COND;
}

static void refer_event_flag_status(struct event_flag *evf, struct EventFlagInfo *info)
{
	info->attr = evf->event.attr;
	info->currPattern = evf->bits;
	info->initPattern = evf->init_bits;
	info->numThreads = evf->event.waiter_count;
	info->option = evf->event.option;
}

int ReferEventFlagStatus(int evfid, struct EventFlagInfo *info)
{
	struct event_flag *evf;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_EVFID;
	}
	refer_event_flag_status(evf, info);
	CpuResumeIntr(state);
	return KE_OK;
}

int iReferEventFlagStatus(int evfid, struct EventFlagInfo *info)
{
	struct event_flag *evf;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	evf = HANDLE_PTR(evfid);
	if (!HANDLE_VALID(evf, TAG_EVF, evfid))
		return KE_UNKNOWN_EVFID;
	refer_event_flag_status(evf, info);
	return KE_OK;
}
