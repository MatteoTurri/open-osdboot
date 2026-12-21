/* DECI2, the debugger protocol of the development tools (libkernl). */

#ifndef SCE_DECI2_H
#define SCE_DECI2_H

#include <eetypes.h>

/* protocol handler events */
#define DECI2_READ          1
#define DECI2_READDONE      2
#define DECI2_WRITE         3
#define DECI2_WRITEDONE     4
#define DECI2_CHSTATUS      5
#define DECI2_ERROR         6

typedef struct {
	u_short length;
	u_short reserved;
	u_short protocol;
	u_char source;
	u_char destination;
} sceDeci2Hdr;

int sceDeci2Open(u_short protocol, void *opt, void (*handler)(int event, int param, void *opt));
int sceDeci2Close(int s);
int sceDeci2ReqSend(int s, char dest);
void sceDeci2Poll(int s);
int sceDeci2ExRecv(int s, void *buf, u_short len);
int sceDeci2ExSend(int s, void *buf, u_short len);
int sceDeci2ExReqSend(int s, char dest);
int sceDeci2ExLock(int s);
int sceDeci2ExUnLock(int s);
int kputs(char *s);

#endif /* SCE_DECI2_H */
