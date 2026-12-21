/* thsemap: semaphores. */

#ifndef IOP_THSEMAP_H
#define IOP_THSEMAP_H

#include <types.h>

struct SemaParam {
	u_int attr;
	u_int option;
	int initCount;
	int maxCount;
};

/* attr */
#define SA_THFIFO           0x000   /* waiting threads queued in order */
#define SA_THPRI            0x001   /* waiting threads queued by priority */
#define SA_IHTHPRI          0x100   /* accepted, and without effect */

int CreateSema(struct SemaParam *param);
int DeleteSema(int semid);
int SignalSema(int semid);
int WaitSema(int semid);

/* the state of a semaphore */
struct SemaInfo {
	u_int attr;
	u_int option;
	int initCount;
	int maxCount;
	int currentCount;
	int numWaitThreads;
	int reserved[2];
};

int iSignalSema(int semid);
int PollSema(int semid);
int ReferSemaStatus(int semid, struct SemaInfo *info);
int iReferSemaStatus(int semid, struct SemaInfo *info);

#endif /* IOP_THSEMAP_H */
