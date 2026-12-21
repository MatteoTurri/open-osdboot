/* THREADMAN: the control blocks of the kernel and what its parts share. */

#ifndef THCOMMON_H
#define THCOMMON_H

#include <types.h>
#include <kerror.h>
#include <thbase.h>

/* a doubly linked list, or a link in one; the head is a node of its own */
struct queue {
	struct queue *next;
	struct queue *prev;
};

/* the kinds of objects, in the tag of each: what a handle must point to */
#define TAG_THREAD          0x7f01
#define TAG_SEMA            0x7f02
#define TAG_EVF             0x7f03
#define TAG_MBX             0x7f04
#define TAG_VPL             0x7f05
#define TAG_FPL             0x7f06

/*
 * A handle packs the word address of the object above the low six bits of
 * its number. Bit zero is always set.
 */
struct heaptag {
	struct queue queue;
	u_short tag;
	u_short id;
};

#define HANDLE_ID_MASK      0x3f
#define MAKE_HANDLE(p)      (((u_int)(p) << 5) | (((p)->tag.id & HANDLE_ID_MASK) << 1) | 1)
#define HANDLE_PTR(h)       ((void *)(((u_int)(h) >> 7) << 2))
#define HANDLE_VALID(p, kind, h) \
    ((p)->tag.tag == (kind) && ((p)->tag.id & HANDLE_ID_MASK) == (((h) >> 1) & HANDLE_ID_MASK))

/* the registers of a thread, kept on its stack while it does not run */
struct regctx {
	u_int type;             /* which registers the frame holds: REGCTX_FULL, or fewer */
	u_int at, v0, v1, a0, a1, a2, a3;
	u_int t0, t1, t2, t3, t4, t5, t6, t7;
	u_int s0, s1, s2, s3, s4, s5, s6, s7;
	u_int t8, t9, k0, k1;
	u_int gp, sp, fp, ra;
	u_int hi, lo;
	u_int sr, pc;
	u_int ictrl;            /* the interrupts on or off */
	u_int unused_94;        /* unused, but part of the layout */
};

/* regctx.type: every register is in the frame */
#define REGCTX_FULL         -2

/* the space a new thread's registers take at the top of its stack, a call frame included */
#define REGCTX_SIZE         (sizeof(struct regctx) + 0x20)

/* a thread */
struct thread {
	struct heaptag tag;     /* its link is in a ready queue, a wait queue or a list of the kernel */
	char status;            /* THS_* */
	short priority;
	struct regctx *context;
	u_int unused_14;        /* unused, but part of the layout */
	u_int unused_18;        /* unused, but part of the layout */
	short wait_type;        /* TSW_* */
	u_short wakeup_count;
	void *wait_object;      /* the object it waits on, or the time it waits */
	struct thread *next;    /* every thread, from the last created */
	u_int event_bits;
	u_short event_mode;
	short init_priority;
	u_int run_clocks_hi;    /* the time it ran, in clock cycles */
	u_int run_clocks_lo;
	void (*entry)();
	void *stack;
	u_int stack_size;
	void *gp;
	u_int attr;
	u_int option;
};

/* the part of a semaphore, an event flag, ... that keeps its waiting threads */
struct event {
	u_int attr;
	int waiter_count;
	struct queue waiters;
	u_int option;
};

/* event.attr of every object: the waiting threads queued by priority, not in the order they came */
#define TA_THPRI            0x01

/* the head of the objects threads wait on */
struct waitobj {
	struct heaptag tag;
	struct event event;
};

/* the number of priorities, 0 to 127, each with its ready queue */
#define PRIORITY_LEVELS     128
#define PRIORITIES_PER_WORD 32
#define QUEUE_MAP_WORDS     (PRIORITY_LEVELS / PRIORITIES_PER_WORD)

/* thread_context.debug_flags */
#define DEBUG_SWITCH        0x03    /* each switch of threads: */
#define DEBUG_SWITCH_BRIEF  0x01    /* the numbers of the two threads */
#define DEBUG_SWITCH_FULL   0x02    /* and their frames */
#define DEBUG_SCHEDULE      0x04    /* the choices of the scheduler */
#define DEBUG_WARNINGS      0x08    /* waits where the interrupts are off */
#define DEBUG_LED           0x20    /* the number of the running thread on the LEDs */

/* the state of the kernel */
struct thread_context {
	struct thread *current;         /* the thread that runs */
	struct thread *run_next;        /* the one to run, or NULL for the scheduler to pick it */
	u_int queue_map[QUEUE_MAP_WORDS];             /* the priorities that have threads ready, a bit each */
	u_int debug_flags;
	struct queue ready_queue[PRIORITY_LEVELS];
	int timer_id;
	volatile u_int time_hi;         /* the wraps of the timer's counter */
	volatile u_int time_lo;         /* last counter value saved to detect a wrap */
	u_int last_timer;
	struct thread *thread_list;     /* every thread, through thread.next */
	struct thread *idle_thread;
	struct queue semaphore;
	struct queue event_flag;
	struct queue mbox;
	struct queue vpool;
	struct queue fpool;
	struct queue alarm;
	struct queue alarm_pool;
	u_short thread_id;              /* the number of the last object of each kind */
	u_short sema_id;
	u_short evflag_id;
	u_short mbox_id;
	u_short vpool_id;               /* unused, but part of the layout */
	u_short fpool_id;               /* unused, but part of the layout */
	u_int alarm_id;
	u_int alarm_count;
	struct queue sleep_queue;
	struct queue delay_queue;
	struct queue dormant_queue;
	struct queue unused_498;        /* unused, but part of the layout */
	struct queue unused_4a0;        /* unused, but part of the layout */
	struct queue delete_queue;
	void *heap;
	int system_status_flag;
	u_int thread_switch_count;
	u_int min_wait;                 /* the shortest time to an alarm, in clock cycles */
	u_int alarm_margin;             /* alarms this close to the first are run with it */
	u_int clock_mult;               /* clock cycles per microsecond: clock_mult / clock_div */
	u_int clock_div;
};

extern struct thread_context thctx;

/* thbase.c */
void readyq_insert_back(struct thread *th);
void readyq_insert_front(struct thread *th);
void readyq_remove(struct thread *th, u_int prio);
int thread_start(struct thread *th, int state);
int thread_leave(int result, int result2, int state, int unused);
int check_thread_stack(void);
void waitlist_insert(struct thread *th, struct waitobj *obj, int prio);
int readyq_highest(void);
void schedule(void);

/* alarm.c */
void alarm_init(void);
long long add64(u_int hi1, u_int lo1, u_int hi2, u_int lo2);

/* list.c */
void list_init(struct queue *list);
int list_empty(struct queue *list);
void list_remove(struct queue *node);
int list_node_is_only(struct queue *node);
void list_insert(struct queue *list, struct queue *node);

/* heap.c */
void *heap_alloc(u_int tag, u_int size);
int heap_free(struct heaptag *p);

/* firstbit.s */
int firstbit(u_int bits);

#endif /* THCOMMON_H */
