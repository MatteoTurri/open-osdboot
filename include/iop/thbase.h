/* thbase: threads. */

#ifndef IOP_THBASE_H
#define IOP_THBASE_H

#include <types.h>

struct ThreadParam {
	u_int attr;
	u_int option;
	void (*entry)();
	int stackSize;
	int initPriority;
};

/* attr */
#define TH_ASM              0x01000000      /* a thread written in assembly */
#define TH_C                0x02000000      /* a thread written in C */
#define TH_UMODE            0x00000008      /* runs in user mode */
#define TH_NO_FILLSTACK     0x00100000      /* rejected by CreateThread */

/* the priorities a thread may have, from the highest, and those of a user thread */
#define TH_PRI_CURRENT          0
#define HIGHEST_PRIORITY        1
#define USER_HIGHEST_PRIORITY   9
#define USER_LOWEST_PRIORITY    123
#define LOWEST_PRIORITY         126

int CreateThread(struct ThreadParam *param);
int DeleteThread(int thid);
int StartThread(int thid, u_long arg);
int ExitThread(void);
int ReleaseWaitThread(int thid);
int GetThreadId(void);
int SleepThread(void);
int WakeupThread(int thid);
int iWakeupThread(int thid);
int DelayThread(int usec);

int StartThreadArgs(int thid, int args, void *argp);
int ExitDeleteThread(void);
int TerminateThread(int thid);
int iTerminateThread(int thid);
int DisableDispatchThread(void);
int EnableDispatchThread(void);
int ChangeThreadPriority(int thid, int priority);
int iChangeThreadPriority(int thid, int priority);
int RotateThreadReadyQueue(int priority);
int iRotateThreadReadyQueue(int priority);
int iReleaseWaitThread(int thid);
int CheckThreadStack(void);
int CancelWakeupThread(int thid);
int iCancelWakeupThread(int thid);
int SuspendThread(int thid);
int iSuspendThread(int thid);
int ResumeThread(int thid);
int iResumeThread(int thid);

/* the calling thread, to the functions that take a thread id */
#define TH_SELF             0

/* ThreadInfo.status */
#define THS_RUN             0x01
#define THS_READY           0x02
#define THS_WAIT            0x04
#define THS_DORMANT         0x10    /* created and not started, or ended */

/* ThreadInfo.waitType: what a waiting thread waits for */
#define TSW_SLEEP           1
#define TSW_DELAY           2
#define TSW_SEMA            3
#define TSW_EVENTFLAG       4
#define TSW_MBX             5
#define TSW_VPL             6
#define TSW_FPL             7

struct ThreadInfo {
	u_int attr;
	u_int option;
	int status;
	void (*entry)();
	void *stack;
	int stackSize;
	void *gpReg;
	int initPriority;
	int currentPriority;
	int waitType;
	int waitId;
	int wakeupCount;
	long *regContext;
	u_int reserved[4];
};

int ReferThreadStatus(int thid, struct ThreadInfo *info);
int iReferThreadStatus(int thid, struct ThreadInfo *info);

/* a time in cycles of the IOP's system clock */
typedef struct {
	u_int low;
	u_int hi;
} SysClock;

/* at the default clock rate of 36.864 MHz: its cycles in a millisecond, and the
   low word of a SysClock for a time in milliseconds */
#define IOP_TICKS_PER_MS        36864
#define MSEC_TO_SYSCLOCK(ms)    ((ms) * IOP_TICKS_PER_MS)

typedef u_int (*AlarmHandler)(void *common);

int SetAlarm(SysClock *clock, AlarmHandler handler, void *common);
int CancelAlarm(AlarmHandler handler, void *common);
void USec2SysClock(u_int usec, SysClock *clock);
int iSetAlarm(SysClock *clock, AlarmHandler handler, void *common);
int iCancelAlarm(AlarmHandler handler, void *common);
void SysClock2USec(SysClock *clock, u_int *sec, u_int *usec);
int GetSystemTime(SysClock *clock);

/* the event flag the system reports its state through */
int GetSystemStatusFlag(void);

#endif /* IOP_THBASE_H */
