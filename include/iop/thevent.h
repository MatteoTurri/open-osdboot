/* thevent: event flags. */

#ifndef IOP_THEVENT_H
#define IOP_THEVENT_H

#include <types.h>

struct EventFlagParam {
	u_int attr;
	u_int option;
	u_int initPattern;
};

/* attr */
#define EA_SINGLE           0x000   /* one thread may wait */
#define EA_MULTI            0x002   /* several threads may wait */

/* WaitEventFlag modes */
#define WEF_AND             0x00
#define WEF_OR              0x01
#define WEF_CLEAR           0x10

/* the state of an event flag */
struct EventFlagInfo {
	u_int attr;
	u_int option;
	u_int initPattern;
	u_int currPattern;
	int numThreads;     /* threads waiting */
	int reserved[2];
};

int CreateEventFlag(struct EventFlagParam *param);
int DeleteEventFlag(int evfid);
int SetEventFlag(int evfid, u_long bitpattern);
int iSetEventFlag(int evfid, u_long bitpattern);
int ClearEventFlag(int evfid, u_long bitpattern);
int WaitEventFlag(int evfid, u_long bitpattern, int waitmode, u_long *resultpat);
int ReferEventFlagStatus(int evfid, struct EventFlagInfo *info);
int iClearEventFlag(int evfid, u_long bitpattern);
int PollEventFlag(int evfid, u_long bitpattern, int waitmode, u_long *resultpat);
int iReferEventFlagStatus(int evfid, struct EventFlagInfo *info);

#endif /* IOP_THEVENT_H */
