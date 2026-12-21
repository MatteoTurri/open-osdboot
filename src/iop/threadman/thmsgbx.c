/* THREADMAN: message boxes. */

#include <intrman.h>
#include <sysmem.h>
#include <thmsgbx.h>
#include "thcommon.h"

/* the messages are a circular list through their heads, the tail linked to the first */
struct mbox {
	struct heaptag tag;
	struct event event;
	int msg_count;
	MsgPacket *tail;
};

int CreateMbx(struct MbxParam *param)
{
	struct mbox *mbx;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (param->attr & ~(MBA_THPRI | MBA_MSPRI))
		return KE_ILLEGAL_ATTR;

	CpuSuspendIntr(&state);
	mbx = heap_alloc(TAG_MBX, sizeof(struct mbox));
	if (mbx == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	mbx->tag.id = ++thctx.mbox_id;
	mbx->event.attr = param->attr;
	mbx->event.option = param->option;
	list_init(&mbx->event.waiters);
	list_insert(&thctx.mbox, &mbx->tag.queue);
	CpuResumeIntr(state);
	return MAKE_HANDLE(mbx);
}

int DeleteMbx(int mbxid)
{
	struct mbox *mbx;
	struct queue *p;
	struct thread *th;
	int waiters;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_MBXID;
	}
	p = mbx->event.waiters.next;
	while (p != &mbx->event.waiters) {
		th = (struct thread *)p;
		p = p->next;
		th->context->v0 = KE_WAIT_DELETE;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		readyq_insert_back(th);
	}
	waiters = mbx->event.waiter_count;
	list_remove(&mbx->tag.queue);
	heap_free(&mbx->tag);
	if (waiters != 0) {
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return KE_OK;
}

/* puts msg into the box: last, or after the messages of its priority and higher */
static void add_message(struct mbox *mbx, MsgPacket *msg)
{
	MsgPacket *p;
	MsgPacket *last;

	mbx->msg_count++;
	if (mbx->tail == NULL) {
		mbx->tail = msg;
		msg->next = msg;
		return;
	}
	if (!(mbx->event.attr & MBA_MSPRI)) {
		msg->next = mbx->tail->next;
		mbx->tail->next = msg;
		mbx->tail = msg;
		return;
	}
	last = p = mbx->tail;
	while (msg->msgPriority >= p->next->msgPriority) {
		p = p->next;
		if (p == last) {
			mbx->tail = msg;
			break;
		}
	}
	msg->next = p->next;
	p->next = msg;
}

/*
 * A thread waiting on the box passed the address for the message to
 * thread_leave(), which keeps it as the value the wait returns: the message
 * is stored there and the wait returns KE_OK.
 */
int SendMbx(int mbxid, MsgPacket *msg)
{
	struct mbox *mbx;
	struct thread *th;
	MsgPacket **recvmsg;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_MBXID;
	}
	if (mbx->event.waiter_count > 0) {
		th = (struct thread *)mbx->event.waiters.next;
		mbx->event.waiter_count--;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		recvmsg = (MsgPacket **)th->context->v0;
		th->context->v0 = KE_OK;
		if (recvmsg != NULL)
			*recvmsg = msg;
		return thread_start(th, state);
	}
	add_message(mbx, msg);
	CpuResumeIntr(state);
	return KE_OK;
}

int iSendMbx(int mbxid, MsgPacket *msg)
{
	struct mbox *mbx;
	struct thread *th;
	MsgPacket **recvmsg;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid))
		return KE_UNKNOWN_MBXID;
	if (mbx->event.waiter_count > 0) {
		th = (struct thread *)mbx->event.waiters.next;
		mbx->event.waiter_count--;
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		recvmsg = (MsgPacket **)th->context->v0;
		th->context->v0 = KE_OK;
		if (recvmsg != NULL)
			*recvmsg = msg;
		readyq_insert_back(th);
		thctx.run_next = NULL;
		return KE_OK;
	}
	add_message(mbx, msg);
	return KE_OK;
}

int ReceiveMbx(MsgPacket **recvmsg, int mbxid)
{
	struct mbox *mbx;
	struct thread *th;
	struct queue *p;
	MsgPacket *msg;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: ReceiveMbx:KE_CAN_NOT_WAIT\n");
	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_MBXID;
	}
	if (mbx->msg_count > 0) {
		mbx->msg_count--;
		msg = mbx->tail->next;
		if (msg == msg->next)
			mbx->tail = NULL;
		else
			mbx->tail->next = msg->next;
		*recvmsg = msg;
		CpuResumeIntr(state);
		return KE_OK;
	}
	th = thctx.current;
	th->status = THS_WAIT;
	th->wait_type = TSW_MBX;
	th->wait_object = mbx;
	thctx.run_next = NULL;
	mbx->event.waiter_count++;
	if (mbx->event.attr & MBA_THPRI) {
		for (p = mbx->event.waiters.next; p != &mbx->event.waiters; p = p->next)
			if (th->priority < ((struct thread *)p)->priority)
				break;
		list_insert(p, &th->tag.queue);
	} else
		list_insert(&mbx->event.waiters, &th->tag.queue);
	return thread_leave((int)recvmsg, 0, state, 0);
}

int PollMbx(MsgPacket **recvmsg, int mbxid)
{
	struct mbox *mbx;
	MsgPacket *msg;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_MBXID;
	}
	if (mbx->msg_count > 0) {
		mbx->msg_count--;
		msg = mbx->tail->next;
		if (msg == msg->next)
			mbx->tail = NULL;
		else
			mbx->tail->next = msg->next;
		*recvmsg = msg;
		CpuResumeIntr(state);
		return KE_OK;
	}
	CpuResumeIntr(state);
	return KE_MBOX_NOMSG;
}

static void refer_mbx_status(struct mbox *mbx, struct MbxInfo *info)
{
	info->attr = mbx->event.attr;
	info->option = mbx->event.option;
	info->numWaitThreads = mbx->event.waiter_count;
	info->numMessage = mbx->msg_count;
	info->topPacket = mbx->tail->next; /* NOTE: bug: reads through NULL when the box is empty */
}

int ReferMbxStatus(int mbxid, struct MbxInfo *info)
{
	struct mbox *mbx;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_MBXID;
	}
	refer_mbx_status(mbx, info);
	CpuResumeIntr(state);
	return KE_OK;
}

int iReferMbxStatus(int mbxid, struct MbxInfo *info)
{
	struct mbox *mbx;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	mbx = HANDLE_PTR(mbxid);
	if (!HANDLE_VALID(mbx, TAG_MBX, mbxid))
		return KE_UNKNOWN_MBXID;
	refer_mbx_status(mbx, info);
	return KE_OK;
}
