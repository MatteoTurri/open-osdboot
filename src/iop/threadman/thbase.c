/* THREADMAN: the kernel of the IOP, its threads and their scheduler. */

#include <loadcore.h>
#include <intrman.h>
#include <sysmem.h>
#include <sysclib.h>
#include <stdio.h>
#include <heaplib.h>
#include <thevent.h>
#include <iopregs.h>
#include "thcommon.h"

ModuleInfo Module = { "Multi_Thread_Manager", 0x0202 };

static char __ps2_libinfo__[16] = "PsIIthreadma2340"; /* unused, but part of the layout */

extern struct _iop_library _exp_thbase;
extern struct _iop_library _exp_thevent;
extern struct _iop_library _exp_thsemap;
extern struct _iop_library _exp_thmsgbx;
extern struct _iop_library _exp_thfpool;
extern struct _iop_library _exp_thvpool;
extern struct _iop_library _exp_thrdman;

struct thread_context thctx;

/* the status register a thread starts with */
#define SR_CU_MASK          0xf0000000  /* the coprocessors usable, as its attr asks */
#define SR_IM_INTC          0x00000400  /* the interrupt of the interrupt controller unmasked */
#define SR_KUP              0x00000008  /* user mode once the thread runs */
#define SR_IEP              0x00000004  /* interrupts on once the thread runs */
/* the attr bits that make the coprocessors 1 to 3 usable */
#define TH_COP_MASK         0xe0000000

/* the memory of each part of the kernel's heap */
#define HEAP_BLOCK_SIZE     0x800

/* the idle thread, which runs when no other can */
#define IDLE_STACK_SIZE     0x200
#define IDLE_PRIORITY       (PRIORITY_LEVELS - 1)
/* the thread that starts the modules of the boot image, and the priority it ends with */
#define BOOT_PRIORITY       HIGHEST_PRIORITY
#define BOOT_INIT_PRIORITY  8
#define BOOT_END_PRIORITY   LOWEST_PRIORITY

/* the LEDs of a development machine, lit by the bits at 0 */
#define POST2               (*(volatile u_char *)IOP_POST2_ADDR)

/* the room a switch of threads through the kernel takes on the stack */
#define STACK_MARGIN        0xa8
#define STACK_ALIGNMENT     0x100
#define STACK_FILL_RESERVE  0x30

static int banner(void *next, int delayed);
static int boot_thread_end(void *next, int delayed);
static void idle_loop(void);
static void stack_overflow(struct thread *th);
static void *new_context(struct regctx *ctx);
static int should_preempt(void);
static int thread_init_and_start(struct thread *th, int state);
static void delete_threads(void);
static u_int delay_alarm(void *arg);

/* the kernel's own state, for the debugger */
struct thread_context *GetThreadCtx(void)
{
	return &thctx;
}

int start(int argc, char *argv[])
{
	struct EventFlagParam evfp;
	int state;
	int i;
	struct thread *idle;
	struct thread *th;
	bootmode_t *mode;

	if (RegisterNonAutoLinkEntries(&_exp_thrdman) != KE_OK)
		return NO_RESIDENT_END;
	if (RegisterLibraryEntries(&_exp_thbase) != KE_OK)
		return NO_RESIDENT_END;
	CpuSuspendIntr(&state);
	RegisterLibraryEntries(&_exp_thevent);
	RegisterLibraryEntries(&_exp_thsemap);
	RegisterLibraryEntries(&_exp_thmsgbx);
	RegisterLibraryEntries(&_exp_thfpool);
	RegisterLibraryEntries(&_exp_thvpool);

	memset(&thctx, 0, sizeof(thctx));
	thctx.debug_flags = DEBUG_WARNINGS;
	thctx.thread_list = NULL;
	list_init(&thctx.semaphore);
	list_init(&thctx.event_flag);
	list_init(&thctx.mbox);
	list_init(&thctx.vpool);
	list_init(&thctx.fpool);
	list_init(&thctx.sleep_queue);
	list_init(&thctx.delay_queue);
	list_init(&thctx.unused_498);
	list_init(&thctx.unused_4a0);
	list_init(&thctx.dormant_queue);
	list_init(&thctx.delete_queue);
	for (i = 0; i < PRIORITY_LEVELS; i++)
		list_init(&thctx.ready_queue[i]);
	thctx.heap = CreateHeap(HEAP_BLOCK_SIZE, HEAP_AUTO_EXTEND);

	/* the idle thread, ready to run */
	idle = heap_alloc(TAG_THREAD, sizeof(struct thread));
	idle->tag.id = ++thctx.thread_id;
	idle->stack_size = IDLE_STACK_SIZE;
	idle->stack = AllocSysMemory(ALLOC_LAST, IDLE_STACK_SIZE, NULL);
	idle->priority = idle->init_priority = IDLE_PRIORITY;
	idle->attr = TH_C;
	idle->status = THS_READY;
	idle->gp = (void *)GetGP();
	idle->entry = idle_loop;
	idle->context = (struct regctx *)((u_char *)idle->stack + ((idle->stack_size >> 2 << 2) - REGCTX_SIZE));
	memset(idle->context, 0, REGCTX_SIZE);
	idle->context->type = REGCTX_FULL;
	idle->context->sp = (u_int)(idle->context + 1);
	idle->context->fp = idle->context->sp;
	idle->context->ra = (u_int)ExitThread;
	idle->context->gp = (u_int)idle->gp;
	idle->context->sr = (idle->attr & SR_CU_MASK) | SR_IM_INTC | SR_IEP;
	idle->context->sr |= idle->attr & SR_KUP;
	idle->context->pc = (u_int)idle->entry;
	idle->context->ictrl = 1;
	thctx.thread_list = idle;
	thctx.idle_thread = idle;
	readyq_insert_back(idle);

	/* the thread that runs now, on the stack it has */
	th = heap_alloc(TAG_THREAD, sizeof(struct thread));
	th->tag.id = ++thctx.thread_id;
	th->stack_size = QueryBlockSize(&i);
	th->stack = QueryBlockTopAddress(&i);
	th->init_priority = BOOT_INIT_PRIORITY;
	th->priority = BOOT_PRIORITY;
	th->attr = TH_C;
	th->status = THS_RUN;
	th->gp = (void *)GetGP();
	th->next = thctx.thread_list;
	thctx.thread_list = th;
	thctx.current = th;
	thctx.run_next = th;
	th->tag.queue.next = NULL;
	th->tag.queue.prev = NULL;

	SetNewCtxCb(new_context);
	SetShouldPreemptCb(should_preempt);
	alarm_init();
	evfp.attr = EA_MULTI;
	evfp.initPattern = 0;
	evfp.option = 0;
	thctx.system_status_flag = CreateEventFlag(&evfp);
	mode = QueryBootMode(BOOT_MODE_RESET);
	if (mode != NULL)
		SetEventFlag(thctx.system_status_flag, 1 << (mode->value & 3));
	AddRebootNotifyHandler(banner, REBOOT_PRIO_DEFAULT, NULL);
	AddRebootNotifyHandler(boot_thread_end, REBOOT_PRIO_LAST, NULL);
	CpuEnableIntr();
	return RESIDENT_END;
}

static int banner(void *next, int delayed)
{
	CpuEnableIntr();
	printf("\r\nIOP Realtime Kernel Ver. 2.1\r\n"
	       "    Copyright 1999-2001 (C) Sony Computer Entertainment Inc. \r\n");
	return 0;
}

/* once every module of the boot image is started: the boot thread steps back, and stays if it is the last */
static int boot_thread_end(void *next, int delayed)
{
	CpuEnableIntr();
	ChangeThreadPriority(TH_SELF, BOOT_END_PRIORITY);
	if (*(int *)next == 0)
		for (;;)
			DelayThread(1000000);
	return 0;
}

static void idle_loop(void)
{
	for (;;)
		;
}

/*
 * Leaves the calling thread for the one the scheduler picks, with the
 * interrupts as state has them. It returns result, and result2 as a second
 * value, unless the thread is given others while it waits.
 */
int thread_leave(int result, int result2, int state, int unused)
{
	__asm__("li $2, 0x20\n\tsyscall");
}

#define PRIORITY_WORD(prio) ((prio) / PRIORITIES_PER_WORD)
#define PRIORITY_BIT(prio)  (1U << ((prio) & (PRIORITIES_PER_WORD - 1)))

void readyq_insert_back(struct thread *th)
{
	u_int prio = th->priority;

	thctx.queue_map[PRIORITY_WORD(prio)] |= PRIORITY_BIT(prio);
	list_insert(&thctx.ready_queue[prio], &th->tag.queue);
}

void readyq_insert_front(struct thread *th)
{
	u_int prio = th->priority;

	thctx.queue_map[PRIORITY_WORD(prio)] |= PRIORITY_BIT(prio);
	list_insert(thctx.ready_queue[prio].next, &th->tag.queue);
}

void readyq_remove(struct thread *th, u_int prio)
{
	if (list_node_is_only(&th->tag.queue))
		thctx.queue_map[PRIORITY_WORD(prio)] &= ~PRIORITY_BIT(prio);
	list_remove(&th->tag.queue);
}

/* makes th ready, and runs it at once if it comes before the calling thread */
int thread_start(struct thread *th, int state)
{
	struct thread *cur = thctx.current;

	if (th->priority < cur->priority) {
		cur->status = THS_READY;
		readyq_insert_front(cur);
		th->status = THS_RUN;
		thctx.run_next = th;
		return thread_leave(0, 0, state, 0);
	}
	th->status = THS_READY;
	readyq_insert_back(th);
	CpuResumeIntr(state);
	return KE_OK;
}

/* the highest priority that has a thread ready, PRIORITY_LEVELS if none has */
int readyq_highest(void)
{
	u_int i;

	for (i = 0; i < QUEUE_MAP_WORDS; i++)
		if (thctx.queue_map[i] != 0)
			return firstbit(thctx.queue_map[i]) + i * PRIORITIES_PER_WORD;
	return PRIORITY_LEVELS;
}

/* picks the thread to run next */
void schedule(void)
{
	struct thread *cur;
	struct thread *th;
	struct queue *q;
	int prio;
	int status;

	cur = thctx.current;
	thctx.run_next = cur;
	status = cur->status;
	if (status != THS_RUN) {
		if (thctx.debug_flags & DEBUG_SCHEDULE)
			Kprintf("    not THS_RUN ");
		prio = readyq_highest();
		if (prio < PRIORITY_LEVELS) {
			q = &thctx.ready_queue[prio];
			th = (struct thread *)q->next;
			if (thctx.debug_flags & DEBUG_SCHEDULE)
				Kprintf(" readyq = %x, newrun = %x:%d, prio = %d", q, th, th->tag.id, prio);
			readyq_remove(th, prio);
			th->status = THS_RUN;
			thctx.run_next = th;
		} else
			Kprintf("Panic: not found executable Thread\n");
	} else {
		prio = readyq_highest();
		if (prio < PRIORITY_LEVELS) {
			q = &thctx.ready_queue[prio];
			if (thctx.debug_flags & DEBUG_SCHEDULE)
				Kprintf("    THS_RUN cp=%d : hp=%d ", cur->priority, prio);
			if (prio < cur->priority) {
				th = (struct thread *)q->next;
				if (thctx.debug_flags & DEBUG_SCHEDULE)
					Kprintf("  readyq = %x, newrun = %x:%d, prio = %d", q, th, th->tag.id, prio);
				readyq_remove(th, prio);
				th->status = THS_RUN;
				thctx.run_next = th;
				cur->status = THS_READY;
				readyq_insert_front(cur);
			}
		} else
			Kprintf("Panic: not found ready Thread\n");
	}
	if (thctx.debug_flags & DEBUG_SCHEDULE)
		Kprintf("\n");
}

static void stack_overflow(struct thread *th)
{
	ModuleInfo_t *mod;

	Kprintf("\nThread (thid=%x, #%d) stack overflow\n Stack = %x, Stack size = %x, SP=%x\n", MAKE_HANDLE(th),
	    th->tag.id, th->stack, th->stack_size, th->context);
	mod = SearchModuleCBByAddr(th->entry);
	if (mod != NULL && mod->name != NULL)
		Kprintf(" Module Name = %s\n", mod->name);
	BREAK();
}

/* the switch of threads: keeps the registers of the one that leaves, gives those of the next */
static void *new_context(struct regctx *ctx)
{
	u_int now;
	long long clocks;

	thctx.thread_switch_count++;
	if (thctx.debug_flags & DEBUG_SWITCH) {
		if ((thctx.debug_flags & DEBUG_SWITCH) == DEBUG_SWITCH_BRIEF)
			Kprintf("[%3d->", thctx.current->tag.id);
		if ((thctx.debug_flags & DEBUG_SWITCH) == DEBUG_SWITCH_FULL)
			Kprintf("switch_context(%x:%x,pc=%x,ei=%x =>%x:%d)\n", ctx, ctx->type, ctx->pc, ctx->ictrl,
			    thctx.current, thctx.current->tag.id);
	}
	thctx.current->context = ctx;
	if ((u_int)ctx < (u_int)thctx.current->stack)
		stack_overflow(thctx.current);
	if (thctx.run_next == NULL) {
		if (!list_empty(&thctx.delete_queue))
			delete_threads();
		schedule();
	}
	if (thctx.current != thctx.run_next) {
		now = GetTimerCounter(thctx.timer_id);
		clocks = add64(0, now - thctx.last_timer, thctx.current->run_clocks_hi, thctx.current->run_clocks_lo);
		thctx.last_timer = now;
		thctx.current->run_clocks_lo = clocks;
		thctx.current->run_clocks_hi = clocks >> 32;
	}
	thctx.current = thctx.run_next;
	if (thctx.debug_flags & DEBUG_SWITCH) {
		if ((thctx.debug_flags & DEBUG_SWITCH) == DEBUG_SWITCH_BRIEF)
			Kprintf("%3d]", thctx.run_next->tag.id);
		if ((thctx.debug_flags & DEBUG_SWITCH) == DEBUG_SWITCH_FULL)
			Kprintf("   switch_context --> %x:%x,pc=%x,ei=%x =>%x:%d\n", thctx.run_next->context,
			    thctx.run_next->context->type, thctx.run_next->context->pc, thctx.run_next->context->ictrl,
			    thctx.run_next, thctx.run_next->tag.id);
	}
	if (thctx.debug_flags & DEBUG_LED)
		POST2 = ~(1 << ((thctx.run_next->tag.id - 1) & 7));
	return thctx.run_next->context;
}

static int should_preempt(void)
{
	return thctx.run_next != thctx.current;
}

/* puts th among the threads waiting on obj, after those of its priority */
void waitlist_insert(struct thread *th, struct waitobj *obj, int prio)
{
	struct queue *p;

	list_remove(&th->tag.queue);
	for (p = obj->event.waiters.next; p != &obj->event.waiters; p = p->next)
		if (prio < ((struct thread *)p)->priority)
			break;
	list_insert(p, &th->tag.queue);
}

int CreateThread(struct ThreadParam *param)
{
	struct thread *th;
	void *stack;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (param->attr & ~(TH_COP_MASK | TH_ASM | TH_C | TH_UMODE))
		return KE_ILLEGAL_ATTR;
	if (param->initPriority < HIGHEST_PRIORITY || param->initPriority > LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if ((u_int)param->entry & 3)
		return KE_ILLEGAL_ENTRY;
	if (param->stackSize < sizeof(struct regctx) * 2)
		return KE_ILLEGAL_STACK_SIZE;

	CpuSuspendIntr(&state);
	th = heap_alloc(TAG_THREAD, sizeof(struct thread));
	if (th == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	param->stackSize = (param->stackSize + STACK_ALIGNMENT - 1) & ~(STACK_ALIGNMENT - 1);
	stack = AllocSysMemory(ALLOC_LAST, param->stackSize, NULL);
	if (stack == NULL) {
		heap_free(&th->tag);
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	th->tag.id = ++thctx.thread_id;
	th->entry = param->entry;
	th->stack_size = param->stackSize;
	th->stack = stack;
	th->init_priority = param->initPriority;
	th->attr = param->attr;
	th->option = param->option;
	th->status = THS_DORMANT;
	th->gp = (void *)GetGP();
	th->next = thctx.thread_list;
	thctx.thread_list = th;
	list_insert(&thctx.dormant_queue, &th->tag.queue);
	if (!(th->attr & TH_NO_FILLSTACK))      /* NOTE: bug: such an attr is refused above */
		memset(th->stack, 0xff, th->stack_size - STACK_FILL_RESERVE);
	CpuResumeIntr(state);
	return MAKE_HANDLE(th);
}

int DeleteThread(int thid)
{
	struct thread *th;
	struct thread *p;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	CpuSuspendIntr(&state);
	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid) || th == thctx.idle_thread) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_THID;
	}
	if (th->status != THS_DORMANT) {
		CpuResumeIntr(state);
		return KE_NOT_DORMANT;
	}
	FreeSysMemory(th->stack);
	list_remove(&th->tag.queue);
	if (thctx.thread_list == th)
		thctx.thread_list = th->next;
	else
		for (p = thctx.thread_list; p->next != NULL; p = p->next)
			if (p->next == th) {
				p->next = th->next;
				break;
			}
	heap_free(&th->tag);
	CpuResumeIntr(state);
	return KE_OK;
}

static int thread_init_and_start(struct thread *th, int state)
{
	th->wait_type = 0;
	th->wait_object = NULL;
	th->wakeup_count = 0;
	th->priority = th->init_priority;
	th->context->type = REGCTX_FULL;
	th->context->sp = (u_int)(th->context + 1);
	th->context->fp = th->context->sp;
	th->context->ra = (u_int)ExitThread;
	th->context->gp = (u_int)th->gp;
	th->context->sr = (th->attr & SR_CU_MASK) | SR_IM_INTC | SR_IEP;
	th->context->sr |= th->attr & SR_KUP;
	th->context->pc = (u_int)th->entry;
	th->context->ictrl = 1;
	list_remove(&th->tag.queue);
	return thread_start(th, state);
}

int StartThread(int thid, u_long arg)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	CpuSuspendIntr(&state);
	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_THID;
	}
	if (th->status != THS_DORMANT) {
		CpuResumeIntr(state);
		return KE_NOT_DORMANT;
	}
	th->context = (struct regctx *)((u_char *)th->stack + ((th->stack_size >> 2 << 2) - REGCTX_SIZE));
	memset(th->context, 0, REGCTX_SIZE);
	th->context->a0 = arg;
	return thread_init_and_start(th, state);
}

int StartThreadArgs(int thid, int args, void *argp)
{
	struct thread *th;
	u_char *sp;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	CpuSuspendIntr(&state);
	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_THID;
	}
	if (th->status != THS_DORMANT) {
		CpuResumeIntr(state);
		return KE_NOT_DORMANT;
	}
	/* On restart the old frame can overlap the arguments at the top of the stack. */
	sp = (u_char *)th->stack + ((th->stack_size >> 2) - ((u_int)(args + 3) >> 2) << 2);
	if (args > 0 && argp != NULL) /* NOTE: bug: no stack space check for arguments and registers */
		memcpy(sp, argp, args);
	memset(th->context, 0, REGCTX_SIZE); /* NOTE: bug: clears the old frame, nothing on first start */
	th->context = (struct regctx *)(sp - REGCTX_SIZE);
	th->context->a0 = args;
	th->context->a1 = (u_int)sp;
	return thread_init_and_start(th, state);
}

int ExitThread(void)
{
	struct thread *th = thctx.current;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	th->status = THS_DORMANT;
	list_insert(&thctx.dormant_queue, &th->tag.queue);
	for (;;) {
		thctx.run_next = NULL;
		thread_leave(0, 0, state, 0);
		Kprintf("panic ! Thread DORMANT !\n");
		BREAK();
	}
}

int ExitDeleteThread(void)
{
	struct thread *th = thctx.current;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	th->status = THS_DORMANT;
	list_insert(&thctx.delete_queue, &th->tag.queue);
	for (;;) {
		thctx.run_next = NULL;
		thread_leave(0, 0, state, 0);
		Kprintf("panic ! Thread ExitDeleted !\n");
		BREAK();
	}
}

/* frees the threads that ended with ExitDeleteThread */
static void delete_threads(void)
{
	struct thread *th;
	struct thread *p;

	while (!list_empty(&thctx.delete_queue)) {
		th = (struct thread *)thctx.delete_queue.next;
		FreeSysMemory(th->stack);
		list_remove(&th->tag.queue);
		if (thctx.thread_list == th)
			thctx.thread_list = th->next;
		else
			for (p = thctx.thread_list; p->next != NULL; p = p->next)
				if (p->next == th) {
					p->next = th->next;
					break;
				}
		heap_free(&th->tag);
	}
}

int TerminateThread(int thid)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	th = HANDLE_PTR(thid);
	if (thid == TH_SELF || th == thctx.current) {
		CpuResumeIntr(state);
		return KE_ILLEGAL_THID;
	}
	if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_THID;
	}
	if (th->status == THS_DORMANT) {
		CpuResumeIntr(state);
		return KE_DORMANT;
	}
	if (th->status == THS_READY)
		readyq_remove(th, th->priority);
	else {
		list_remove(&th->tag.queue);
		if (th->status == THS_WAIT) {
			switch (th->wait_type) {
			case TSW_DELAY:
				CancelAlarm(delay_alarm, th);
				break;
			case TSW_SEMA:
			case TSW_EVENTFLAG:
			case TSW_MBX:
			case TSW_VPL:
			case TSW_FPL:
				((struct waitobj *)th->wait_object)->event.waiter_count--;
				break;
			}
		}
	}
	th->status = THS_DORMANT;
	list_insert(&thctx.dormant_queue, &th->tag.queue);
	CpuResumeIntr(state);
	return KE_OK;
}

int iTerminateThread(int thid)
{
	struct thread *th;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid))
		return KE_UNKNOWN_THID;
	if (th->status == THS_DORMANT)
		return KE_DORMANT;
	if (th == thctx.current)
		thctx.run_next = NULL;
	else if (th->status == THS_READY)
		readyq_remove(th, th->priority);
	else {
		list_remove(&th->tag.queue);
		if (th->status == THS_WAIT) {
			switch (th->wait_type) {
			case TSW_DELAY:
				iCancelAlarm(delay_alarm, th);
				break;
			case TSW_SEMA:
			case TSW_EVENTFLAG:
			case TSW_MBX:
			case TSW_VPL:
			case TSW_FPL:
				((struct waitobj *)th->wait_object)->event.waiter_count--;
				break;
			}
		}
	}
	th->status = THS_DORMANT;
	list_insert(&thctx.dormant_queue, &th->tag.queue);
	return KE_OK;
}

int DisableDispatchThread(void)
{
	return KE_ERROR;
}

int EnableDispatchThread(void)
{
	return KE_ERROR;
}

#define WAIT_BY_PRIORITY(th) (((struct waitobj *)(th)->wait_object)->event.attr & TA_THPRI)

int ChangeThreadPriority(int thid, int priority)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	if (thid == TH_SELF)
		th = thctx.current;
	else {
		th = HANDLE_PTR(thid);
		if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
			CpuResumeIntr(state);
			return KE_UNKNOWN_THID;
		}
		if (th->status == THS_DORMANT) {
			CpuResumeIntr(state);
			return KE_DORMANT;
		}
	}
	if (priority == TH_PRI_CURRENT)
		priority = thctx.current->priority;
	else if (priority < HIGHEST_PRIORITY || priority > LOWEST_PRIORITY) {
		CpuResumeIntr(state);
		return KE_ILLEGAL_PRIORITY;
	}
	if (th == thctx.current) {
		if (priority < readyq_highest()) {
			th->priority = priority;
			CpuResumeIntr(state);
			return KE_OK;
		}
		th->status = THS_READY;
		th->priority = priority;
		readyq_insert_back(th);
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	if (th->status == THS_READY) {
		readyq_remove(th, th->priority);
		th->priority = priority;
		return thread_start(th, state);
	}
	th->priority = priority;
	if (th->status == THS_WAIT && WAIT_BY_PRIORITY(th)) /* NOTE: bug: no object for sleep or delay */
		waitlist_insert(th, th->wait_object, priority);
	CpuResumeIntr(state);
	return KE_OK;
}

int iChangeThreadPriority(int thid, int priority)
{
	struct thread *th;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid))
		return KE_UNKNOWN_THID;
	if (th->status == THS_DORMANT)
		return KE_DORMANT;
	if (priority == TH_PRI_CURRENT)
		priority = thctx.current->priority;
	else if (priority < HIGHEST_PRIORITY || priority > LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	if (th == thctx.current) {
		th->status = THS_READY;
		th->priority = priority;
		readyq_insert_back(th);
		thctx.run_next = NULL;
	} else if (th->status == THS_READY) {
		readyq_remove(th, th->priority);
		th->priority = priority;
		readyq_insert_back(th);
		thctx.run_next = NULL;
	} else {
		th->priority = priority;
		if (th->status == THS_WAIT && WAIT_BY_PRIORITY(th)) /* NOTE: bug: no object for sleep or delay */
			waitlist_insert(th, th->wait_object, priority);
	}
	return KE_OK;
}

int RotateThreadReadyQueue(int priority)
{
	struct thread *th;
	struct queue *q;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if ((u_int)priority > LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;

	CpuSuspendIntr(&state);
	th = thctx.current;
	if (priority == TH_PRI_CURRENT)
		priority = th->priority;
	q = &thctx.ready_queue[priority];
	if (list_empty(q)) {
		CpuResumeIntr(state);
		return KE_OK;
	}
	if (priority == th->priority) {
		th->status = THS_READY;
		readyq_insert_back(th);
		thctx.run_next = NULL;
		return thread_leave(0, 0, state, 0);
	}
	th = (struct thread *)thctx.ready_queue[priority].next;
	list_remove(&th->tag.queue);
	list_insert(q, &th->tag.queue);
	CpuResumeIntr(state);
	return KE_OK;
}

int iRotateThreadReadyQueue(int priority)
{
	struct thread *th;
	struct queue *q;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	th = thctx.current;
	if (priority == TH_PRI_CURRENT) {
		/* Include threads made ready during the interrupt. */
		priority = readyq_highest();
		if (th->priority < priority)
			priority = th->priority;
	} else if (priority < HIGHEST_PRIORITY || priority > LOWEST_PRIORITY)
		return KE_ILLEGAL_PRIORITY;
	q = &thctx.ready_queue[priority];
	if (!list_empty(q)) {
		if (priority == th->priority) {
			th->status = THS_READY;
			readyq_insert_back(th);
			thctx.run_next = NULL;
		} else {
			th = (struct thread *)thctx.ready_queue[priority].next;
			list_remove(&th->tag.queue);
			list_insert(q, &th->tag.queue);
		}
	}
	return KE_OK;
}

int ReleaseWaitThread(int thid)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	th = HANDLE_PTR(thid);
	if (thid == TH_SELF || th == thctx.current) {
		CpuResumeIntr(state);
		return KE_ILLEGAL_THID;
	}
	if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_THID;
	}
	if (th->status != THS_WAIT) {
		CpuResumeIntr(state);
		return KE_NOT_WAIT;
	}
	th->context->v0 = KE_RELEASE_WAIT;
	list_remove(&th->tag.queue);
	th->status = THS_READY;
	switch (th->wait_type) {
	case TSW_DELAY:
		CancelAlarm(delay_alarm, th);
		break;
	case TSW_SEMA:
	case TSW_EVENTFLAG:
	case TSW_MBX:
	case TSW_VPL:
	case TSW_FPL:
		((struct waitobj *)th->wait_object)->event.waiter_count--;
		break;
	}
	return thread_start(th, state);
}

int iReleaseWaitThread(int thid)
{
	struct thread *th;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid))
		return KE_UNKNOWN_THID;
	if (th->status != THS_WAIT)
		return KE_NOT_WAIT;
	th->context->v0 = KE_RELEASE_WAIT;
	list_remove(&th->tag.queue);
	th->status = THS_READY;
	switch (th->wait_type) {
	case TSW_DELAY:
		iCancelAlarm(delay_alarm, th);
		break;
	case TSW_SEMA:
	case TSW_EVENTFLAG:
	case TSW_MBX:
	case TSW_VPL:
	case TSW_FPL:
		((struct waitobj *)th->wait_object)->event.waiter_count--;
		break;
	}
	readyq_insert_back(th);
	thctx.run_next = NULL;
	return KE_OK;
}

int GetThreadId(void)
{
	struct thread *th = thctx.current;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	return MAKE_HANDLE(th);
}

/*
 * Returns the free stack of the calling thread. When too little is left, a
 * switch through the kernel has it report the overflow.
 */
int check_thread_stack(void)
{
	int size;

	size = (int)&size - (int)thctx.current->stack;
	if (size < STACK_MARGIN) {
		CpuDisableIntr();
		Kprintf("CheckThreadStack()\n");
		/* a call frame below the stack pointer, as a new thread has above its registers */
		__builtin_alloca(REGCTX_SIZE - sizeof(struct regctx));
		thread_leave(0, 0, 0, 0);
	}
	return size;
}

int CheckThreadStack(void)
{
	if (QueryIntrContext())
		return 0;
	return check_thread_stack();
}

static void refer_thread_status(struct thread *th, struct ThreadInfo *info)
{
	memset(info, 0, sizeof(struct ThreadInfo));
	info->status = th->status;
	info->currentPriority = th->priority;
	info->initPriority = th->init_priority;
	info->entry = th->entry;
	info->stack = th->stack;
	info->stackSize = th->stack_size;
	info->gpReg = th->gp;
	info->attr = th->attr;
	info->option = th->option;
	if (info->status == THS_WAIT) {
		info->waitType = th->wait_type;
		if (th->wait_type == TSW_DELAY)
			info->waitId = (int)th->wait_object;
		else if (th->wait_object != NULL)
			info->waitId = MAKE_HANDLE((struct waitobj *)th->wait_object);
	}
	info->wakeupCount = th->wakeup_count;
	if (info->status != THS_DORMANT) {
		info->reserved[0] = th->run_clocks_hi;
		info->reserved[1] = th->run_clocks_lo;
	}
	if (info->status != THS_DORMANT && info->status != THS_RUN)
		info->regContext = (long *)th->context;
	else
		info->regContext = NULL;
}

int ReferThreadStatus(int thid, struct ThreadInfo *info)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	if (thid == TH_SELF)
		th = thctx.current;
	else {
		th = HANDLE_PTR(thid);
		if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
			CpuResumeIntr(state);
			return KE_UNKNOWN_THID;
		}
	}
	refer_thread_status(th, info);
	CpuResumeIntr(state);
	return KE_OK;
}

int iReferThreadStatus(int thid, struct ThreadInfo *info)
{
	struct thread *th;

	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;
	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid))
		return KE_UNKNOWN_THID;
	refer_thread_status(th, info);
	return KE_OK;
}

int SleepThread(void)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: SleepThread KE_CAN_NOT_WAIT\n");
	check_thread_stack();
	th = thctx.current;
	if (th->wakeup_count != 0) {
		th->wakeup_count--;
		CpuResumeIntr(state);
		return KE_OK;
	}
	th->status = THS_WAIT;
	th->wait_type = TSW_SLEEP;
	th->wait_object = NULL;
	thctx.run_next = NULL;
	list_insert(&thctx.sleep_queue, &th->tag.queue);
	return thread_leave(0, 0, state, 0);
}

int WakeupThread(int thid)
{
	struct thread *th;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	CpuSuspendIntr(&state);
	th = HANDLE_PTR(thid);
	if (th == thctx.current) {
		CpuResumeIntr(state);
		return KE_ILLEGAL_THID;
	}
	if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
		CpuResumeIntr(state);
		return KE_UNKNOWN_THID;
	}
	if (th->status == THS_DORMANT) {
		CpuResumeIntr(state);
		return KE_DORMANT;
	}
	if (th->status == THS_WAIT && th->wait_type == TSW_SLEEP) {
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		return thread_start(th, state);
	}
	th->wakeup_count++;
	CpuResumeIntr(state);
	return KE_OK;
}

int iWakeupThread(int thid)
{
	struct thread *th;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid))
		return KE_UNKNOWN_THID;
	if (th->status == THS_DORMANT)
		return KE_DORMANT;
	if (th->status == THS_WAIT && th->wait_type == TSW_SLEEP) {
		list_remove(&th->tag.queue);
		th->status = THS_READY;
		readyq_insert_back(th);
		thctx.run_next = NULL;
	} else
		th->wakeup_count++;
	return KE_OK;
}

int CancelWakeupThread(int thid)
{
	struct thread *th;
	int count;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	if (thid == TH_SELF)
		th = thctx.current;
	else {
		th = HANDLE_PTR(thid);
		if (!HANDLE_VALID(th, TAG_THREAD, thid)) {
			CpuResumeIntr(state);
			return KE_UNKNOWN_THID;
		}
	}
	count = th->wakeup_count;
	th->wakeup_count = 0;
	CpuResumeIntr(state);
	return count;
}

int iCancelWakeupThread(int thid)
{
	struct thread *th;
	int count;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;
	if (thid == TH_SELF)
		return KE_ILLEGAL_THID;

	th = HANDLE_PTR(thid);
	if (!HANDLE_VALID(th, TAG_THREAD, thid))
		return KE_UNKNOWN_THID;
	count = th->wakeup_count;
	th->wakeup_count = 0;
	return count;
}

int SuspendThread(int thid)
{
	return KE_ERROR;
}

int iSuspendThread(int thid)
{
	return KE_ERROR;
}

int ResumeThread(int thid)
{
	return KE_ERROR;
}

int iResumeThread(int thid)
{
	return KE_ERROR;
}

/* the alarm that ends the wait of DelayThread */
static u_int delay_alarm(void *arg)
{
	struct thread *th = arg;

	list_remove(&th->tag.queue);
	th->status = THS_READY;
	readyq_insert_back(th);
	thctx.run_next = NULL;
	return 0;
}

int DelayThread(int usec)
{
	SysClock clock;
	struct thread *th;
	int ret;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	USec2SysClock(usec, &clock);
	if (CpuSuspendIntr(&state) == KE_CPUDI && (thctx.debug_flags & DEBUG_WARNINGS))
		Kprintf("WARNING: DelayThread KE_CAN_NOT_WAIT\n");
	check_thread_stack();
	th = thctx.current;
	ret = SetAlarm(&clock, delay_alarm, th);
	if (ret == KE_OK) {
		th->status = THS_WAIT;
		th->wait_type = TSW_DELAY;
		th->wait_object = (void *)usec;
		thctx.run_next = NULL;
		list_insert(&thctx.delay_queue, &th->tag.queue);
		return thread_leave(0, 0, state, 0);
	}
	CpuResumeIntr(state);
	return ret;
}

int GetSystemStatusFlag(void)
{
	return thctx.system_status_flag;
}
