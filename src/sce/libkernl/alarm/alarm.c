/* libkernl 2340: alarm calls installed in kernel memory by InitAlarm.
 * Alarms are sorted by expiry in timer 3 counts. The first target sets
 * the compare interrupt for all alarms due at that count. */

#include <stddef.h>
#include <eekernel.h>
#include "../libkernl_internal.h"

/* timer 3, through kseg1 */
#define T3_COUNT    ((volatile u_int *)0xb0001800)
#define T3_MODE     ((volatile u_int *)0xb0001810)
#define T3_COMP     ((volatile u_int *)0xb0001820)

/* values of T3_MODE, all counting H-blanks */
#define T3_MODE_STOP    0x0083  /* compare interrupt off */
#define T3_MODE_DONE    0x0483  /* compare interrupt off, equal flag cleared */
#define T3_MODE_RUN     0x0583  /* compare interrupt on, equal flag cleared */

#define INTC_STAT   ((volatile u_int *)0x1000f000)
#define INTC_TIM3   12

#define T3_PERIOD   0x10000
#define MAX_ALARMS  64

struct alarm {
	u_short target;     /* the count at which it goes off */
	u_short start;      /* the count when it was set */
	int id;
	void (*handler)(int, u_short, void *);
	void *arg;
	u_int gp;           /* the handler's $gp */
};

void AlarmHandler(void);
void CallHandler(void *entry, void (*handler)(int, u_short, void *), int id, u_short target, void *arg);
void ReturnFromHandler(void);

static int AlarmCount = 0;
static u_long AlarmStatus = 0;  /* one bit for each id in use */
static struct alarm Alarms[MAX_ALARMS];

static struct syscall_ent Entries[] = {
	{ ALARM_SET, SetAlarm },
	{ ALARM_ISET, SetAlarm },
	{ ALARM_RELEASE, ReleaseAlarm },
	{ ALARM_IRELEASE, ReleaseAlarm },
	{ ALARM_INTERRUPT, AlarmHandler },
	{ ALARM_RETURN, ReturnFromHandler },
};

static int CountFrom(int start, int count);
static int InsertAlarm(int now, int target);
static int _SetAlarm(u_short time, void (*handler)(int, u_short, void *), void *arg);
static void SetCompare(u_int target);

/* Takes the lowest free id, or returns -1. */
static inline int NewId(void)
{
	int i;

	for (i = 0; i < MAX_ALARMS; i++) {
		if (((AlarmStatus >> i) & 1) == 0) {
			AlarmStatus |= (u_long)1 << i;
			return i;
		}
	}
	return -1;
}

/* Returns the replacement entry for a kernel dispatch slot. */
void *GetEntryAddress(int num)
{
	u_int i;

	for (i = 0; i < sizeof(Entries) / sizeof(Entries[0]); i++) {
		if (num == Entries[i].num) {
			return Entries[i].func;
		}
	}
	return NULL;
}

/* Extends a timer 3 count across one wrap relative to start. */
static int CountFrom(int start, int count)
{
	if (count < start) {
		return count | T3_PERIOD;
	}
	return count;
}

/* Makes room in the list for an alarm going off at target, set at count now,
 * and returns its place. */
static int InsertAlarm(int now, int target)
{
	int pos;
	int i;

	for (pos = 0; pos < AlarmCount; pos++) {
		if (target < CountFrom(now, Alarms[pos].target)) {
			for (i = AlarmCount - 1; i >= pos; i--) {
				Alarms[i + 1] = Alarms[i];
			}
			break;
		}
	}
	return pos;
}

static int _SetAlarm(u_short time, void (*handler)(int, u_short, void *), void *arg)
{
	u_int gp;
	u_int now;
	u_int target = time;
	int id;
	int pos;

	now = *T3_COUNT;
	target += now;
	if (AlarmCount >= MAX_ALARMS) {
		return -1;
	}
	id = NewId();
	if (id < 0) {
		return id;
	}
	__asm__ volatile("move %0, $gp" : "=r"(gp));
	pos = InsertAlarm(now, target);
	Alarms[pos].target = target;
	Alarms[pos].start = now;
	Alarms[pos].id = id;
	Alarms[pos].handler = handler;
	Alarms[pos].arg = arg;
	Alarms[pos].gp = gp;
	AlarmCount++;
	SetCompare(Alarms[0].target);
	return Alarms[pos].id;
}

/* Takes an alarm out of the list and returns the count of timer 3 since it
 * was set, or -1 if there is none with that id or it is going off. */
int ReleaseAlarm(int id)
{
	int ret;
	int i;
	int j;
	u_short start;

	ret = -1;
	if (AlarmCount > 0) {     /* redundant as written */
		for (i = 0; i < AlarmCount; i++) {
			if (id == Alarms[i].id) {
				/* A pending timer interrupt owns this group of alarms. */
				if (Alarms[i].target == *T3_COMP && (*INTC_STAT & (1 << INTC_TIM3))) {
					return -1;
				}
				start = Alarms[i].start;
				for (j = i; j < AlarmCount - 1; j++) {
					Alarms[j] = Alarms[j + 1];
				}
				AlarmCount--;
				AlarmStatus &= ~((u_long)1 << id);
				if (i == 0) {
					SetCompare(Alarms[0].target);
				}
				if (AlarmCount == 0) {
					*T3_MODE = T3_MODE_STOP;
				}
				ret = CountFrom(start, *T3_COUNT) - start;
				break;
			}
		}
	}
	__asm__ volatile("sync");
	return ret;
}

int SetAlarm(u_short time, void (*handler)(int, u_short, void *), void *arg)
{
	int ret;

	ret = _SetAlarm(time, handler, arg);
	__asm__ volatile("sync");
	return ret;
}

static void SetCompare(u_int target)
{
	*T3_COMP = target;
	__asm__ volatile("sync");
	*T3_MODE = T3_MODE_RUN;
}

/* Runs handlers with the same target in user mode, each with its own $gp. */
void AlarmHandler(void)
{
	struct alarm alarm;
	u_int gp;
	int i;

	/* Arm the next distinct target before entering user mode. */
	for (i = 0; i < AlarmCount; i++) {
		if (Alarms[0].target != Alarms[i].target) {
			SetCompare(Alarms[i].target);
			break;
		}
	}
	do {
		alarm = Alarms[0];
		AlarmCount--;
		for (i = 0; i < AlarmCount; i++) {
			Alarms[i] = Alarms[i + 1];
		}
		__asm__ volatile("move %0, $gp; move $gp, %1" : "=&r"(gp) : "r"(alarm.gp));
		AlarmStatus &= ~((u_long)1 << alarm.id);
		CallHandler((void *)EENULL_ADDR, alarm.handler, alarm.id, alarm.target, alarm.arg);
		__asm__ volatile("move $gp, %0" : : "r"(gp));
	} while (AlarmCount > 0 && alarm.target == Alarms[0].target);
	if (AlarmCount > 0) {
		SetCompare(Alarms[0].target);
	} else {
		*T3_MODE = T3_MODE_DONE;
	}
	ExitHandler();
}
