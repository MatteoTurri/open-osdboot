/* THREADMAN: the system clock and the alarms. */

#include <intrman.h>
#include <loadcore.h>
#include <timrman.h>
#include <thbase.h>
#include "thcommon.h"

#define BOOT_CLOCK_25MHZ    200

/* an alarm: the handler to call once the system clock reaches target */
struct alarm {
	struct heaptag tag;
	long long target;
	AlarmHandler handler;
	void *common;
};

/* a time of the system clock, as one number or as its two words */
union sysclock {
	long long ll;
	SysClock clock;
};

/*
 * The multiplier: a product, or a quotient and a remainder, in HI and LO,
 * which the conversions keep for the code they interrupt. DIVU also traps a
 * division by zero and leaves the quotient in a.
 */
#define MULTU(a, b)         __asm__ volatile ("multu %0, %1" : : "r" (a), "r" (b))
#define DIVU(a, b)          __asm__ volatile ("divu %0, %1" : : "r" (a), "r" (b))
#define MFHI(x)             __asm__ volatile ("mfhi %0" : "=r" (x))
#define MFLO(x)             __asm__ volatile ("mflo %0" : "=r" (x))
#define MTHI(x)             __asm__ volatile ("mthi %0" : : "r" (x))
#define MTLO(x)             __asm__ volatile ("mtlo %0" : : "r" (x))

/* the alarm due every 2^32 clock cycles, so that the timer interrupts before each wrap */
#define ALARM_WRAP_ID       1
#define TIMER_PERIOD        (1LL << 32)
#define MIN_WAIT_USEC       100
#define WRAP_LEAD_USEC      2000

/* the alarms kept for reuse rather than freed: those numbered up to this */
#define ALARM_POOL_SIZE     32

static struct alarm *alarm_alloc(void);
static void alarm_free(struct alarm *alarm);
static long long as_u64(u_int hi, u_int lo);

static int timer_handler(void *common);
static void update_timer_compare(int timid, long long now, struct queue *list);
static void alarm_insert(struct queue *list, struct alarm *alarm);
static void mul64(SysClock *dst, SysClock *src, u_int mul);
static void div64(SysClock *dst, SysClock *src, u_int div, u_int *rem);

/* sets up the hardware timer that counts the system clock and fires the alarms */
void alarm_init(void)
{
	SysClock clock;
	bootmode_t *bootmode;
	int timid;
	struct alarm *alarm;
	int i;
	int state;

	/* 36.864 MHz */
	thctx.clock_mult = 4608;
	thctx.clock_div = 125;
	bootmode = QueryBootMode(BOOT_MODE_CLOCK);
	if (bootmode != NULL && bootmode->value == BOOT_CLOCK_25MHZ) {
		thctx.clock_mult = 25;
		thctx.clock_div = 1;
	}
	USec2SysClock(MIN_WAIT_USEC, &clock);
	thctx.min_wait = clock.low;
	thctx.alarm_margin = clock.low << 1;

	timid = AllocHardTimer(TC_SYSCLOCK, 32, 1);
	thctx.timer_id = timid;
	RegisterIntrHandler(GetHardTimerIntrCode(timid), HTYPE_C, timer_handler, &thctx);
	list_init(&thctx.alarm);
	list_init(&thctx.alarm_pool);
	thctx.alarm_id = 0;

	CpuSuspendIntr(&state);
	alarm = alarm_alloc();
	list_insert(&thctx.alarm, &alarm->tag.queue);
	USec2SysClock(WRAP_LEAD_USEC, &clock);
	alarm->target = TIMER_PERIOD - clock.low;
	thctx.alarm_count = 1;
	for (i = ALARM_WRAP_ID + 1; i < ALARM_POOL_SIZE; i++) {
		alarm = heap_alloc(0, sizeof(struct alarm));
		alarm->tag.id = ++thctx.alarm_id; /* NOTE: bug: written through NULL when the heap is full */
		alarm_free(alarm);
	}
	SetTimerMode(timid, 0);
	SetTimerCompare(timid, clock.low);
	SetTimerCounter(timid, 0);
	SetTimerMode(timid, TM_COMPARE_INTR | TM_OVERFLOW_INTR | TM_REPEAT_INTR);
	EnableIntr(GetHardTimerIntrCode(timid));
	CpuResumeIntr(state);
}

/* the interrupt of the timer: counts its wraps and calls the alarms that are due */
static int timer_handler(void *common)
{
	struct thread_context *tc = common;
	u_int status;
	u_int counter;
	struct alarm *alarm;
	struct alarm *next;
	long long now;
	u_int wait;

	status = GetTimerStatus(tc->timer_id);
	counter = GetTimerCounter(tc->timer_id);
	if (status & TM_OVERFLOWED) {
		tc->time_hi++;
		tc->time_lo = counter;
	}
	if (status & TM_COMPARE_REACHED) {
		alarm = (struct alarm *)tc->alarm.next;
		for (;;) {
			counter = GetTimerCounter(tc->timer_id);
			if (counter < tc->time_lo && (GetTimerStatus(tc->timer_id) & TM_OVERFLOWED)) {
				tc->time_hi++;
				tc->time_lo = counter;
			}
			now = as_u64(tc->time_hi, counter);
			if (alarm == (struct alarm *)&tc->alarm)
				break;
			next = (struct alarm *)alarm->tag.queue.next;
			if (now < alarm->target)
				break;
			list_remove(&alarm->tag.queue);
			if (alarm->tag.id == ALARM_WRAP_ID) {
				alarm->target += TIMER_PERIOD;
				alarm_insert(&tc->alarm, alarm);
			} else {
				wait = alarm->handler(alarm->common);
				if (wait == 0) {
					alarm_free(alarm);
					tc->alarm_count--;
				} else {
					alarm->target += wait < tc->min_wait ? tc->min_wait : wait;
					alarm_insert(&tc->alarm, alarm);
				}
			}
			alarm = next;
		}
		update_timer_compare(tc->timer_id, now, &thctx.alarm);
	}
	return 1;
}

/*
 * Sets the compare value of the timer for the first alarm of list, or the
 * last one due within the margin of it, never closer than the margin.
 */
static void update_timer_compare(int timid, long long now, struct queue *list)
{
	struct alarm *first;
	struct alarm *last;
	struct alarm *p;

	first = (struct alarm *)list->next;
	last = first;
	for (p = first; p != (struct alarm *)list; p = (struct alarm *)p->tag.queue.next) {
		if (p->target >= first->target + thctx.alarm_margin)
			break;
		last = p;
	}
	if (last->target - now < thctx.alarm_margin)
		SetTimerCompare(timid, GetTimerCounter(timid) + thctx.alarm_margin);
	else
		SetTimerCompare(timid, last->target);
}

void USec2SysClock(u_int usec, SysClock *clock)
{
	u_int hi;
	u_int lo;

	MFHI(hi);
	MFLO(lo);
	clock->hi = 0;
	clock->low = usec;
	mul64(clock, clock, thctx.clock_mult);
	div64(clock, clock, thctx.clock_div, NULL);
	MTHI(hi);
	MTLO(lo);
}

void SysClock2USec(SysClock *clock, u_int *sec, u_int *usec)
{
	SysClock t;
	u_int hi;
	u_int lo;

	MFHI(hi);
	MFLO(lo);
	mul64(&t, clock, thctx.clock_div);
	div64(&t, &t, thctx.clock_mult, NULL);
	div64(&t, &t, 1000000, usec);
	*sec = t.low;
	MTHI(hi);
	MTLO(lo);
}

static int read_sys_time(SysClock *clock)
{
	u_int hi;
	u_int counter;

	hi = thctx.time_hi;
	counter = GetTimerCounter(thctx.timer_id);
	if (counter < thctx.time_lo)
		hi++;
	else
		thctx.time_lo = counter;
	if (clock != NULL) {
		clock->hi = hi;
		clock->low = counter;
	}
	return 0;
}

int GetSystemTime(SysClock *clock)
{
	return CpuInvokeInKmode(read_sys_time, clock);
}

int SetAlarm(SysClock *clock, AlarmHandler handler, void *common)
{
	struct alarm *alarm;
	struct queue *p;
	SysClock now;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	for (p = thctx.alarm.next; p != &thctx.alarm; p = p->next) {
		if (((struct alarm *)p)->handler == handler && ((struct alarm *)p)->common == common) {
			CpuResumeIntr(state);
			return KE_FOUND_HANDLER;
		}
	}
	alarm = alarm_alloc();
	if (alarm == NULL) {
		CpuResumeIntr(state);
		return KE_NO_MEMORY;
	}
	if (clock->hi == 0 && clock->low < thctx.min_wait)
		clock->low = thctx.min_wait;
	GetSystemTime(&now);
	as_u64(now.hi, now.low);        /* redundant as written */
	alarm->target = add64(clock->hi, clock->low, now.hi, now.low);
	alarm->handler = handler;
	alarm->common = common;
	thctx.alarm_count++;
	alarm_insert(&thctx.alarm, alarm);
	GetSystemTime(&now);
	update_timer_compare(thctx.timer_id, as_u64(now.hi, now.low), &thctx.alarm);
	CpuResumeIntr(state);
	return KE_OK;
}

int iSetAlarm(SysClock *clock, AlarmHandler handler, void *common)
{
	struct alarm *alarm;
	struct queue *p;
	SysClock now;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	for (p = thctx.alarm.next; p != &thctx.alarm; p = p->next)
		if (((struct alarm *)p)->handler == handler && ((struct alarm *)p)->common == common)
			return KE_FOUND_HANDLER;
	alarm = alarm_alloc();
	if (alarm == NULL)
		return KE_NO_MEMORY;
	if (clock->hi == 0 && clock->low < thctx.min_wait)
		clock->low = thctx.min_wait;
	read_sys_time(&now);
	as_u64(now.hi, now.low);        /* redundant as written */
	alarm->target = add64(clock->hi, clock->low, now.hi, now.low);
	alarm->handler = handler;
	alarm->common = common;
	thctx.alarm_count++;
	alarm_insert(&thctx.alarm, alarm);
	read_sys_time(&now);
	update_timer_compare(thctx.timer_id, as_u64(now.hi, now.low), &thctx.alarm);
	return KE_OK;
}

/* puts alarm into list, which is in the order of their targets */
static void alarm_insert(struct queue *list, struct alarm *alarm)
{
	struct queue *p;

	for (p = list->next; p != list; p = p->next)
		if (alarm->target < ((struct alarm *)p)->target)
			break;
	list_insert(p, &alarm->tag.queue);
}

int CancelAlarm(AlarmHandler handler, void *common)
{
	struct alarm *alarm;
	struct queue *p;
	int state;

	if (QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	CpuSuspendIntr(&state);
	for (p = thctx.alarm.next; p != &thctx.alarm; p = p->next) {
		alarm = (struct alarm *)p;
		if (alarm->handler == handler && alarm->common == common) {
			list_remove(&alarm->tag.queue);
			alarm_free(alarm);
			thctx.alarm_count--;
			CpuResumeIntr(state);
			return KE_OK;
		}
	}
	CpuResumeIntr(state);
	return KE_NOTFOUND_HANDLER;
}

int iCancelAlarm(AlarmHandler handler, void *common)
{
	struct alarm *alarm;
	struct queue *p;

	if (!QueryIntrContext())
		return KE_ILLEGAL_CONTEXT;

	for (p = thctx.alarm.next; p != &thctx.alarm; p = p->next) {
		alarm = (struct alarm *)p;
		if (alarm->handler == handler && alarm->common == common) {
			list_remove(&alarm->tag.queue);
			alarm_free(alarm);
			thctx.alarm_count--;
			return KE_OK;
		}
	}
	return KE_NOTFOUND_HANDLER;
}

/* dst = src * mul, in 64 bits */
static void mul64(SysClock *dst, SysClock *src, u_int mul)
{
	u_int hi;
	u_int lo;

	MULTU(src->low, mul);
	MFHI(hi);
	MFLO(lo);
	MULTU(src->hi, mul);
	MFLO(mul);
	if (dst != NULL) {
		dst->hi = hi + mul;
		dst->low = lo;
	}
}

/* dst = src / div and *rem = src % div, a byte at a time below the high word */
static void div64(SysClock *dst, SysClock *src, u_int div, u_int *rem)
{
	u_int qhi;
	u_int qlo;
	u_int lo;
	u_int r;
	u_int q;
	int i;

	qhi = 0;
	lo = src->low;
	DIVU(src->hi, div);
	MFHI(r);
	MFLO(qlo);
	for (i = 0; i < 4; i++) {
		r = (r << 8) | (lo >> 24);
		lo <<= 8;
		DIVU(r, div);
		qhi = (qhi << 8) | (qlo >> 24);
		qlo <<= 8;
		MFHI(r);
		MFLO(q);
		qlo += q;
	}
	if (dst != NULL) {
		dst->hi = qhi;
		dst->low = qlo;
	}
	if (rem != NULL)
		*rem = r;
}

static struct alarm *alarm_alloc(void)
{
	struct alarm *alarm;

	if (list_empty(&thctx.alarm_pool)) {
		alarm = heap_alloc(0, sizeof(struct alarm));
		alarm->tag.id = ++thctx.alarm_id;   /* NOTE: bug: written through NULL when the heap is full */
	} else {
		alarm = (struct alarm *)thctx.alarm_pool.next;
		list_remove(&alarm->tag.queue);
	}
	return alarm;
}

static void alarm_free(struct alarm *alarm)
{
	if (alarm->tag.id <= ALARM_POOL_SIZE)
		list_insert(&thctx.alarm_pool, &alarm->tag.queue);
	else
		heap_free(&alarm->tag);
}

long long add64(u_int hi1, u_int lo1, u_int hi2, u_int lo2)
{
	union sysclock a, b;

	a.clock.low = lo1;
	a.clock.hi = hi1;
	b.clock.low = lo2;
	b.clock.hi = hi2;
	return a.ll + b.ll;
}

static long long as_u64(u_int hi, u_int lo)
{
	union sysclock t;

	t.clock.low = lo;
	t.clock.hi = hi;
	return t.ll;
}
