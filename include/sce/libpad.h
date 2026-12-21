/* libpad: controllers through the IOP pad manager. */

#ifndef SCE_LIBPAD_H
#define SCE_LIBPAD_H

#include <eetypes.h>

#define scePadStateDiscon   0
#define scePadStateFindPad  1
#define scePadStateFindCTP1 2
#define scePadStateExecCmd  5
#define scePadStateStable   6
#define scePadStateError    7
#define scePadStateClosed   99

#define scePadReqStateComplete 0
#define scePadReqStateFaild    1
#define scePadReqStateBusy     2

/* the frame buffers of a port, in quadwords */
#define scePadDmaBufferMax  16

#define InfoModeCurID     1
#define InfoModeCurExID   2
#define InfoModeCurExOffs 3
#define InfoModeIdTable   4

#define InfoActFunc  1
#define InfoActSub   2
#define InfoActSize  3
#define InfoActCurr  4

int scePadInit(int mode);
int scePadInit2(int mode);
int scePadEnd(void);
int scePadPortOpen(int port, int slot, u_long128 *addr);
int scePadPortClose(int port, int slot);
int scePadRead(int port, int slot, u_char *rdata);
int scePadGetState(int port, int slot);
int scePadGetReqState(int port, int slot);
int scePadSetReqState(int port, int slot, int state);
void scePadStateIntToStr(int state, char *str);
void scePadReqIntToStr(int state, char *str);
int scePadInfoAct(int port, int slot, int actno, int term);
int scePadInfoComb(int port, int slot, int listno, int offs);
int scePadInfoMode(int port, int slot, int term, int offs);
int scePadSetMainMode(int port, int slot, int offs, int lock);
int scePadSetActDirect(int port, int slot, const u_char *data);
int scePadSetActAlign(int port, int slot, const u_char *data);
int scePadGetButtonMask(int port, int slot);
int scePadSetButtonInfo(int port, int slot, int info);
int scePadInfoPressMode(int port, int slot);
int scePadEnterPressMode(int port, int slot);
int scePadExitPressMode(int port, int slot);
int scePadSetVrefParam(int port, int slot, const u_char *data);
int scePadGetPortMax(void);
int scePadGetSlotMax(int port);
int scePadGetModVersion(void);
int scePadSetWarningLevel(int level);
int scePadGetFrameCount(int port, int slot);

#endif /* SCE_LIBPAD_H */
