/*
 * TIMEMANI: the timer manager, which hands out the six hardware counters of
 * the IOP and runs their interrupt handlers.
 *
 * A timer id holds the number of its counter plus one in its top four bits,
 * and the address of the counter's registers shifted right by four in the
 * others.
 */

#include <kernel.h>
#include <iopregs.h>
#include <intrman.h>
#include <timrman.h>
#include <kerror.h>

static char __ps2_libinfo__[16] = "PsIItimemani2340"; /* unused, but part of the layout */

ModuleInfo Module = { "Timer_Manager", 0x0201 };

extern struct _iop_library _exp_timrman;

#define NUM_TIMERS          6
#define NUM_TIMERS_16       3       /* counters 0-2 count on 16 bits, 3-5 on 32 */

#define HOLD_REG            ((volatile u_int *)0xbf8014b0)
#define HOLD_MODE_REG       ((volatile u_int *)0xbf8014c0)
#define HOLD_MODE_BITS      4
#define HOLD_MODE_MASK      0xf     /* a field of 4 bits per hold source; its meaning is not known */

/* the registers of the counters */
#define RTC0_ADDR           0xbf801100
#define RTC1_ADDR           0xbf801110
#define RTC2_ADDR           0xbf801120
#define RTC3_ADDR           0xbf801480
#define RTC4_ADDR           0xbf801490
#define RTC5_ADDR           0xbf8014a0

/* the registers of a counter, from its address */
#define COUNT_REG           0x0
#define MODE_REG            0x4
#define COMPARE_REG         0x8
#define REG16(addr, reg)    (*(volatile u_short *)((addr) + (reg)))
#define REG32(addr, reg)    (*(volatile u_int *)((addr) + (reg)))

/* the address bit of the 32-bit counters 3-5 */
#define TIMER_32BIT         0x400

/* in the setup of a timer: SetupHardTimer has been called */
#define TIMER_SET_UP        0x80000000

struct timer {
	u_int addr;             /* of its registers */
	char sources;           /* TC_* */
	char size;              /* 16 or 32 bits */
	short max_prescale;
	char intrcode;
	char users;
	char intr_registered;
	int mode;               /* as it runs, 0 stopped */
	int setup;              /* from SetupHardTimer */
	u_short timeup_flags;
	u_short overflow_flags;
	u_int compare;
	TimerHandler timeup_handler;
	void *timeup_common;
	TimerHandler overflow_handler;
	void *overflow_common;
};

static struct timer timers[NUM_TIMERS] = {
	{ RTC0_ADDR, TC_SYSCLOCK | TC_PIXEL | TC_HOLD, 16, 1, INUM_RTC0 },
	{ RTC1_ADDR, TC_SYSCLOCK | TC_HLINE | TC_HOLD, 16, 1, INUM_RTC1 },
	{ RTC2_ADDR, TC_SYSCLOCK, 16, 8, INUM_RTC2 },
	{ RTC3_ADDR, TC_SYSCLOCK | TC_HLINE, 32, 1, INUM_RTC3 },
	{ RTC4_ADDR, TC_SYSCLOCK, 32, 256, INUM_RTC4 },
	{ RTC5_ADDR, TC_SYSCLOCK, 32, 256, INUM_RTC5 },
};

/* the order AllocHardTimer tries the counters in */
static int alloc_order[NUM_TIMERS] = { 2, 5, 4, 3, 0, 1 };

#define TIMER_INDEX(timid)  (((u_int)(timid) >> 28) - 1)
#define TIMER_ID(t)         (((t)->addr >> 4) | (((t) - timers + 1) << 28))
#define TIMER_ADDR(timid)   ((u_int)(timid) << 4)

int start(int argc, char *argv[])
{
	int prid;
	int i;

	__asm__ volatile("mfc0 %0, $15" : "=r"(prid));   /* PRId */
	if (prid < PRID_IOP2) {
		return NO_RESIDENT_END;
	}
	if (*IOP_SBUS_CTRL & SBUS_CTRL_PS1_MODE) {
		return NO_RESIDENT_END;
	}
	for (i = 0; i < NUM_TIMERS; i++) {
		timers[i].users = 0;
	}
	if (RegisterLibraryEntries(&_exp_timrman) != 0) {
		return NO_RESIDENT_END;
	}
	return RESIDENT_END;
}

void *GetTimersTable(void)
{
	return timers;
}

int AllocHardTimer(int source, int size, int prescale)
{
	struct timer *t;
	int oldstat;
	int i;

	if (QueryIntrContext()) {
		return KE_ILLEGAL_CONTEXT;
	}
	CpuSuspendIntr(&oldstat);
	for (i = 0; i < NUM_TIMERS; i++) {
		t = &timers[alloc_order[i]];
		if (t->users == 0 && (source & t->sources) && t->size == size && prescale <= t->max_prescale) {
			SetTimerMode(TIMER_ID(t), 0);
			DisableIntr(t->intrcode, NULL);
			t->users++;
			t->setup = 0;
			t->timeup_flags = 0;
			t->overflow_flags = 0;
			t->timeup_handler = NULL;
			t->overflow_handler = NULL;
			CpuResumeIntr(oldstat);
			return TIMER_ID(t);
		}
	}
	CpuResumeIntr(oldstat);
	return KE_NO_TIMER;
}

/* Shares a timer another module has allocated and runs in a mode. */
int ReferHardTimer(int source, int size, int mode, int modemask)
{
	struct timer *t;
	int oldstat;
	int i;

	if (QueryIntrContext()) {
		return KE_ILLEGAL_CONTEXT;
	}
	CpuSuspendIntr(&oldstat);
	for (i = 0, t = timers; i < NUM_TIMERS; i++, t++) {
		if (t->users != 0 && t->mode != 0 && (source & t->sources) && t->size == size
		    && (t->mode & modemask) == mode) {
			t->users++; /* NOTE: bug: 256 references wrap to zero and the timer looks free */
			CpuResumeIntr(oldstat);
			return TIMER_ID(t);
		}
	}
	CpuResumeIntr(oldstat);
	return KE_NO_TIMER;
}

int GetHardTimerIntrCode(int timid)
{
	int n = TIMER_INDEX(timid);

	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	return timers[n].intrcode;
}

int FreeHardTimer(int timid)
{
	struct timer *t;
	int oldstat;
	int n;

	if (QueryIntrContext()) {
		return KE_ILLEGAL_CONTEXT;
	}
	n = TIMER_INDEX(timid);
	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	t = &timers[n];
	CpuSuspendIntr(&oldstat);
	if (t->users == 0) {
		CpuResumeIntr(oldstat);
		return KE_ILLEGAL_TIMERID;
	}
	if (--t->users == 0) {
		SetTimerMode(timid, 0);
		DisableIntr(t->intrcode, NULL);
		t->setup = 0;
		t->timeup_flags = 0;
		t->overflow_flags = 0;
		t->timeup_handler = NULL;
		t->overflow_handler = NULL;
		if (t->intr_registered) {
			ReleaseIntrHandler(t->intrcode);
		}
		t->intr_registered = 0;
	}
	CpuResumeIntr(oldstat);
	return KE_OK;
}

void SetTimerMode(int timid, int mode)
{
	int n = TIMER_INDEX(timid);

	if (n >= 0 && n < NUM_TIMERS) {
		timers[n].mode = mode;
		REG16(TIMER_ADDR(timid), MODE_REG) = mode;
	}
}

int GetTimerMode(int timid)
{
	int n = TIMER_INDEX(timid);

	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	return timers[n].mode;
}

u_int GetTimerStatus(int timid)
{
	return REG16(TIMER_ADDR(timid), MODE_REG);
}

void SetTimerCounter(int timid, u_int count)
{
	u_int addr = TIMER_ADDR(timid);

	if (addr & TIMER_32BIT) {
		REG32(addr, COUNT_REG) = count;
	} else {
		REG16(addr, COUNT_REG) = count;
	}
}

u_int GetTimerCounter(int timid)
{
	u_int addr = TIMER_ADDR(timid);

	if (addr & TIMER_32BIT) {
		return REG32(addr, COUNT_REG);
	}
	return REG16(addr, COUNT_REG);
}

void SetTimerCompare(int timid, u_int compare)
{
	u_int addr = TIMER_ADDR(timid);

	if (addr & TIMER_32BIT) {
		REG32(addr, COMPARE_REG) = compare;
	} else {
		REG16(addr, COMPARE_REG) = compare;
	}
}

u_int GetTimerCompare(int timid)
{
	u_int addr = TIMER_ADDR(timid);

	if (addr & TIMER_32BIT) {
		return REG32(addr, COMPARE_REG);
	}
	return REG16(addr, COMPARE_REG);
}

void SetHoldMode(int holdnum, int mode)
{
	*HOLD_MODE_REG = (*HOLD_MODE_REG & ~(HOLD_MODE_MASK << (holdnum * HOLD_MODE_BITS)))
	    | ((mode & HOLD_MODE_MASK) << (holdnum * HOLD_MODE_BITS));
}

u_int GetHoldMode(int holdnum)
{
	return (*HOLD_MODE_REG >> (holdnum * HOLD_MODE_BITS)) & HOLD_MODE_MASK;
}

u_int GetHoldReg(int holdnum)
{
	return HOLD_REG[holdnum];
}

/*
 * Sets the handler called when the counter reaches compare; it returns the next compare value, 0 to stop
 * the timer.
 */
int SetTimerHandler(int timid, u_int compare, TimerHandler handler, void *common)
{
	struct timer *t;
	int oldstat;
	int n = TIMER_INDEX(timid);
	int ret;

	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	t = &timers[n];
	CpuSuspendIntr(&oldstat);
	if (t->mode != 0) {
		ret = KE_TIMER_BUSY;
	} else {
		t->compare = compare;
		t->timeup_handler = handler;
		t->timeup_common = common;
		if (handler != NULL) {
			t->timeup_flags = TM_REPEAT_INTR | TM_COMPARE_INTR | TM_ZERO_RETURN;
		} else {
			t->timeup_flags = 0;
		}
		ret = KE_OK;
	}
	CpuResumeIntr(oldstat);
	return ret;
}

/* Sets the handler called when the counter overflows: it returns 0 to stop the timer. */
int SetOverflowHandler(int timid, TimerHandler handler, void *common)
{
	struct timer *t;
	int oldstat;
	int n = TIMER_INDEX(timid);
	int ret;

	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	t = &timers[n];
	CpuSuspendIntr(&oldstat);
	if (t->mode != 0) {
		ret = KE_TIMER_BUSY;
	} else {
		t->overflow_handler = handler;
		t->overflow_common = common;
		if (handler != NULL) {
			t->overflow_flags = TM_REPEAT_INTR | TM_OVERFLOW_INTR;
		} else {
			t->overflow_flags = 0;
		}
		ret = KE_OK;
	}
	CpuResumeIntr(oldstat);
	return ret;
}

/* Returns 0 to leave the interrupt of the counter disabled, once the timer has stopped. */
static int timer_intr(void *common)
{
	struct timer *t = common;
	int stop = 0;
	u_int status = REG16(t->addr, MODE_REG);
	u_int compare;

	if ((status & TM_OVERFLOWED) && t->overflow_flags != 0) {
		if (t->overflow_handler(t->overflow_common) == 0) {
			stop = TM_OVERFLOW_INTR;
		}
	}
	if ((status & TM_COMPARE_REACHED) && t->timeup_flags != 0) {
		compare = t->timeup_handler(t->timeup_common);
		if (compare == 0) {
			stop |= TM_COMPARE_INTR;
		} else if (t->size == 16) {
			REG16(t->addr, COMPARE_REG) = compare;
		} else {
			REG32(t->addr, COMPARE_REG) = compare;
		}
	}
	if (stop || t->mode == 0) {
		t->mode = 0;
		REG16(t->addr, MODE_REG) = 0;
		return 0;
	}
	return 1;
}

int SetupHardTimer(int timid, int source, int mode, int prescale)
{
	struct timer *t;
	int oldstat;
	int n;
	u_int setup;
	int ret;

	if (QueryIntrContext()) {
		return KE_ILLEGAL_CONTEXT;
	}
	n = TIMER_INDEX(timid);
	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	t = &timers[n];
	CpuSuspendIntr(&oldstat);
	ret = KE_TIMER_BUSY;
	if (t->mode != 0) {
		goto out;
	}
	t->setup = 0;
	if (!t->intr_registered) {
		DisableIntr(t->intrcode, NULL);
		ret = RegisterIntrHandler(t->intrcode, HTYPE_C, timer_intr, t);
		if (ret < 0) {
			goto out;
		}
		t->intr_registered = 1;
	}
	setup = TIMER_SET_UP;
	switch (mode) {
	case TM_NO_GATE:
	case TM_GATE_MODE_0:
	case TM_GATE_MODE_1:
	case TM_GATE_MODE_2:
	case TM_GATE_MODE_3:
		setup |= mode;
		break;
	default:
		ret = KE_ILLEGAL_MODE;
		goto out;
	}
	ret = KE_ILLEGAL_SOURCE;
	switch (source) {
	case TC_SYSCLOCK:
		if ((t->sources & source) == 0) {
			goto out;
		}
		ret = KE_ILLEGAL_PRESCALE;
		if (t->max_prescale < prescale) {
			goto out;
		}
		/* convert the requested divisor to mode bits */
		switch (prescale) {
		case 1:
			break;
		case 8:
			if (n < NUM_TIMERS_16) {
				setup |= TM_PRESCALE_8;
			} else {
				setup |= TM_PRESCALE_8_EX;
			}
			break;
		case 16:
			setup |= TM_PRESCALE_16;
			break;
		case 256:
			setup |= TM_PRESCALE_256;
			break;
		default:
			goto out;
		}
		break;
	case TC_PIXEL:
	case TC_HLINE:
		if ((t->sources & source) == 0) {
			goto out;
		}
		setup |= TM_EXT_SIGNAL;
		break;
	default:
		goto out;
	}
	ret = KE_OK;
	t->setup = setup;
out:
	CpuResumeIntr(oldstat);
	return ret;
}

int StartHardTimer(int timid)
{
	struct timer *t;
	int oldstat;
	int n = TIMER_INDEX(timid);
	int ret;
	int mode;

	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	t = &timers[n];
	CpuSuspendIntr(&oldstat);
	if (t->mode != 0) {
		ret = KE_TIMER_BUSY;
	} else if (t->setup == 0) {
		ret = KE_TIMER_NOT_SETUP;
	} else {
		REG16(t->addr, MODE_REG) = 0;
		REG16(t->addr, MODE_REG);           /* clears the status bits */
		if (t->timeup_flags != 0) {
			if (n < NUM_TIMERS_16) {
				REG16(t->addr, COMPARE_REG) = t->compare;
			} else {
				REG32(t->addr, COMPARE_REG) = t->compare;
			}
		}
		mode = t->setup | t->timeup_flags | t->overflow_flags;
		t->mode = mode;
		CpuResumeIntr(oldstat);
		REG16(t->addr, MODE_REG) = mode;
		if (mode & (TM_COMPARE_INTR | TM_OVERFLOW_INTR)) {
			EnableIntr(t->intrcode);
		}
		return KE_OK;
	}
	CpuResumeIntr(oldstat);
	return ret;
}

int StopHardTimer(int timid)
{
	struct timer *t;
	int oldstat;
	int n = TIMER_INDEX(timid);
	int ret;

	if (n < 0 || n >= NUM_TIMERS) {
		return KE_ILLEGAL_TIMERID;
	}
	t = &timers[n];
	CpuSuspendIntr(&oldstat);
	if (t->mode == 0) {
		ret = KE_TIMER_NOT_INUSE;
	} else {
		if (t->mode & (TM_COMPARE_INTR | TM_OVERFLOW_INTR)) {
			DisableIntr(t->intrcode, NULL);
		}
		ret = KE_OK;
		t->mode = 0;
		REG16(t->addr, MODE_REG) = 0;
	}
	CpuResumeIntr(oldstat);
	return ret;
}
