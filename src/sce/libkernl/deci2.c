/* libkernl 2340: DECI2 sockets, through the kernel's Deci2Call. The sceDeci2Ex
 * calls are the ones to use from a protocol handler. */

#include <eekernel.h>
#include <deci2.h>
#include "libkernl_internal.h"

/* Deci2Call() functions; negated, the call comes from a protocol handler */
#define DECI2_OPEN          1
#define DECI2_CLOSE         2
#define DECI2_REQSEND       3
#define DECI2_POLL          4
#define DECI2_EXRECV        5
#define DECI2_EXSEND        6
#define DECI2_EXREQSEND     7
#define DECI2_EXLOCK        8
#define DECI2_EXUNLOCK      9
#define DECI2_KPUTS         0x10

static u_int userarea[22] __attribute__((aligned(64)));

int sceDeci2Open(u_short protocol, void *opt, void (*handler)(int event, int param, void *opt))
{
	u_int param[4];

	param[0] = protocol;
	param[1] = (u_int)opt;
	param[2] = (u_int)handler;
	param[3] = (u_int)UNCACHED(userarea);
	return Deci2Call(DECI2_OPEN, param);
}

int sceDeci2Close(int s)
{
	u_int param[1];

	param[0] = s;
	return Deci2Call(DECI2_CLOSE, param);
}

int sceDeci2ReqSend(int s, char dest)
{
	u_int param[2];

	param[0] = s;
	param[1] = dest;
	return Deci2Call(DECI2_REQSEND, param);
}

void sceDeci2Poll(int s)
{
	u_int param[1];

	param[0] = s;
	Deci2Call(DECI2_POLL, param);
}

int sceDeci2ExRecv(int s, void *buf, u_short len)
{
	u_int param[3];

	param[0] = s;
	param[1] = (u_int)buf;
	param[2] = len;
	return Deci2Call(-DECI2_EXRECV, param);
}

int sceDeci2ExSend(int s, void *buf, u_short len)
{
	u_int param[3];

	param[0] = s;
	param[1] = (u_int)buf;
	param[2] = len;
	return Deci2Call(-DECI2_EXSEND, param);
}

int sceDeci2ExReqSend(int s, char dest)
{
	u_int param[2];

	param[0] = s;
	param[1] = dest;
	return Deci2Call(-DECI2_EXREQSEND, param);
}

int sceDeci2ExLock(int s)
{
	u_int param[1];

	param[0] = s;
	return Deci2Call(-DECI2_EXLOCK, param);
}

int sceDeci2ExUnLock(int s)
{
	u_int param[1];

	param[0] = s;
	return Deci2Call(-DECI2_EXUNLOCK, param);
}

int kputs(char *s)
{
	u_int param[1];

	param[0] = (u_int)s;
	return Deci2Call(DECI2_KPUTS, param);
}
